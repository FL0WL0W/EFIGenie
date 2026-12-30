#pragma once

#include "ITimerService.h"
#include <memory>

namespace EFIGenie
{
    // Foreground only, with the timer interrupt running. UnScheduleTask posts
    // a request, so Scheduled == false alone cannot rule out a queued start.
    // A one-shot behind the cancellations observes their completion. The
    // timer drops its callback reference if the update queue was full.
    inline void CancelTasks(EmbeddedIOServices::ITimerService &timer,
                            EmbeddedIOServices::Task *first, EmbeddedIOServices::Task *second = nullptr)
    {
        auto complete = std::make_shared<volatile bool>(false);
        do
        {
            *complete = false;
            timer.UnScheduleTask(first);
            if (second) timer.UnScheduleTask(second);
            timer.ScheduleCallBack([complete] { *complete = true; }, timer.GetTick());
            while (complete.use_count() > 1) {}
        } while (!*complete || first->Scheduled || (second && second->Scheduled));
    }
}
