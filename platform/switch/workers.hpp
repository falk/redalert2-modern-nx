// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Two single-slot workers. Only the game thread submits and joins. A false
// return leaves the caller responsible for doing the work synchronously.
extern "C" bool ra2_worker_start(unsigned slot, void (*run)(void *), void *context);
extern "C" void ra2_worker_wait(unsigned slot);
extern "C" void ra2_workers_shutdown();
