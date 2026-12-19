// SPDX-License-Identifier: GPL-3.0-or-later
// One target and one primary weapon for this sweep. Cache only the range
// predicate. Keep cell occupancy, movement and random decisions in order.
// Each bucket compares four exact XYZ triples in parallel (NEON on ARM64).
            using Lanes = int __attribute__((ext_vector_type(4)));
            struct Bucket { Lanes x, y, z, result; unsigned next; };
            Bucket ranges[8] = {};
            auto cached_range = [&]() {
                const unsigned key = (unsigned(trycoord.X) >> 8) * 3 +
                                     (unsigned(trycoord.Y) >> 8);
                Bucket &b = ranges[key & 7];
                Lanes hits = (b.x == trycoord.X) & (b.y == trycoord.Y) &
                             (b.z == trycoord.Z) & b.result;
                int answer = __builtin_reduce_or(hits);
                if (answer) return answer == 2;
                bool ok = @query@;
                unsigned i = b.next++ & 3;
                b.x[i] = trycoord.X;
                b.y[i] = trycoord.Y;
                b.z[i] = trycoord.Z;
                b.result[i] = ok ? 2 : 1;
                return ok;
            };
