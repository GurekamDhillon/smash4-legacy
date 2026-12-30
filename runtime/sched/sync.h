// The console's locks and queues, kept in guest memory where the game put them, so a save state holds them.
// Layouts from devkitPro wut, include/coreinit (zlib license). SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "scheduler.h"

// Global sync is a POSIX function declared by unistd.h, including via <atomic>.
namespace guest_sync {
void mutex_init(uint32_t m);
void mutex_lock(uint32_t m);                  // the same thread may lock it again
bool mutex_try(uint32_t m);
void mutex_unlock(uint32_t m);

void cond_init(uint32_t c);
void cond_wait(uint32_t c, uint32_t m);
void cond_signal(uint32_t c);                 // wakes everyone, as the console does

void event_init(uint32_t e, bool value, bool automatic);
void event_signal(uint32_t e);
void event_signal_all(uint32_t e);
void event_reset(uint32_t e);
bool event_wait(uint32_t e, uint64_t ticks = sched::NEVER);

void semaphore_init(uint32_t s, int32_t count);
int32_t semaphore_wait(uint32_t s);           // both return the count from before
int32_t semaphore_signal(uint32_t s);
int32_t semaphore_try(uint32_t s);

struct Message { uint32_t v[4]; };
void queue_init(uint32_t q, uint32_t messages, uint32_t size);
bool queue_send(uint32_t q, const Message& message, bool block, bool urgent);
bool queue_receive(uint32_t q, Message& message, bool block);
}  // namespace guest_sync
