// Keeps the guest thread and the GPU thread on separate physical cores.
//
// Measured on w01 (Vulkan, unthrottled, 8-core SMT CPU): left to the scheduler
// the two busy threads ran at 36-60 fields/s, and with one logical CPU per core
// at 60-67, because two hardware threads of one core share its execution units.
// Each thread gets a whole core (both of its logical CPUs) and a priority one
// step above normal, because a pinned thread can't move away from a busy core.
// What compiles during the game (shader threads, the pack builder) stays off
// those cores; other threads are left alone. With only two cores nothing is
// raised or kept away: there would be no CPU left for the rest. Windows only;
// elsewhere it does nothing (raising a priority needs privileges there).
#pragma once

#include <cstdint>

namespace gp7 {

enum class ThreadRole { Guest, Gpu };

// Off until set: main.cpp turns it on with --window or --pin-threads (not for
// batches, whose many hosts would all pick the same two cores). Call before the
// threads start.
void SetThreadPlacement(bool on);
// Moves the calling thread to its role's core. False when placement is off, the
// CPU has fewer than two usable cores, or the system refused.
bool PlaceThisThread(ThreadRole role);
// Moves the calling thread off the two cores, once the guest thread runs on its
// core (before that, shaders may be prebuilt on every core). Cheap to repeat.
void KeepThisThreadOffGameCores();
// The logical CPUs for background processes during the game: all of this
// process except the two cores. 0: no restriction (placement off, two cores or
// fewer, or several processor groups).
std::uint64_t BackgroundCpuMask();
// Every logical CPU this process may use; 0 when unknown.
std::uint64_t ProcessCpuMask();

} // namespace gp7
