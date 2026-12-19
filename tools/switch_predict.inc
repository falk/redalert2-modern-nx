// SPDX-License-Identifier: GPL-3.0-or-later
    static_assert(SUBZONE_COUNT == 3 && SUBZONE_FINE == 0, "unexpected hierarchy");
    // Run the pinned engine's own loop with private queues and local
    // membership stamps. A wrong prediction can only waste work.
    auto solve = [&](int subzone_level, RoutePrediction *job) -> bool {
        auto *HierQueue = job ? &job->queue : this->HierQueue;
        auto *HierNodePool = job ? job->nodes : this->HierNodePool;
        auto *HierSubzonePath = job ? job->path : this->HierSubzonePath;
        auto *HierSubzonePathCount = job ? job->lengths : this->HierSubzonePathCount;
        int UniqueID = job ? job->stamp : this->UniqueID;
@level@
        return true;
    };
    // Small local tests and retries with banned edges stay sequential.
    auto &src = Map.CellSubzones[Map.Get_Cell_Zone_Index(from)];
    auto &dst = Map.CellSubzones[Map.Get_Cell_Zone_Index(to)];
    bool eligible = src.SubzoneID[SUBZONE_COARSE] != dst.SubzoneID[SUBZONE_COARSE];
    for (int l=0; l<SUBZONE_COUNT; ++l)
        if (HierBannedEdges[l].Count() || Map.SubzoneTrackingEntryCount[l]>32768) eligible=false;
#ifdef RA2_SWITCH_VERIFY_PATHS
    if (verify_reference) eligible=false;
#endif
    if (eligible) {
        static RoutePrediction jobs[2];
        static unsigned attempted[2], accepted[2];
        struct Task {
            decltype(solve) *fn;
            int level;
            RoutePrediction *job;
        } tasks[2];
        bool running[2] = {};
        for (int l=0; l<2; ++l) {
            auto &job=jobs[l];
            if (!job.expectedCount || job.stamp==2147483647) continue;
            // Do not launch when either endpoint already disproves the guess.
            if (job.expected[0]!=src.SubzoneID[l+1] ||
                job.expected[job.expectedCount-1]!=dst.SubzoneID[l+1]) continue;
            ++job.stamp;
            for (int i=0;i<job.expectedCount;++i) job.parent[job.expected[i]]=job.stamp;
            tasks[l]={&solve,l,&job};
            running[l]=ra2_worker_start(l, [](void *p) {
                auto &task=*static_cast<Task *>(p);
                task.job->solved=(*task.fn)(task.level,task.job);
            }, &tasks[l]);
            attempted[l]+=running[l];
        }
        bool success=solve(SUBZONE_COARSE,nullptr);
        for (int l=1; l>=0; --l) {
            if (running[l]) ra2_worker_wait(l);
            if (!success) continue; // still join the remaining worker
            auto &job=jobs[l];
            auto *ids=HierSubzonePath[l+1];
            int count=HierSubzonePathCount[l+1];
            if (running[l] && job.matches(ids,count)) {
                ++accepted[l];
                HierSubzonePathCount[l]=job.lengths[l];
                for (int i=0; i<job.lengths[l]; ++i) {
                    int id=job.path[l][i];
                    HierSubzonePath[l][i]=id;
                    HierOnPath[l][id]=UniqueID;
                }
            } else {
                success=solve(l,nullptr);
            }
            job.remember(ids,count);
        }
        static unsigned queries;
        if (++queries==64 || queries%1024==0)
            fprintf(stderr,"parallel routes %u middle=%u/%u fine=%u/%u\n",queries,
                    accepted[1],attempted[1],accepted[0],attempted[0]);
        return success;
    }
