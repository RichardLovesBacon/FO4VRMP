#pragma once

#include <mutex>
#include <vector>

namespace RE
{
    class TESTopicInfoEvent;
}

namespace fo4vrmp
{
    /**
     * Logs who speaks which line (the game's topic info events): the first step to sharing what characters say. It
     * shows whether the event comes in VR, and who talks, such as the other player's stand-in. Nothing is sent yet.
     *
     * Events may come on any thread; update, on the game thread, logs them.
     */
    class SpeechWatch : public RE::BSTEventSink<RE::TESTopicInfoEvent>
    {
    public:
        // Listens for the events; call once the game's data is loaded
        void registerSink();

        // Logs the lines spoken since the last call (the first few one by one, then a count every 30 s)
        void update(std::uint64_t nowMs);

        RE::BSEventNotifyControl ProcessEvent(const RE::TESTopicInfoEvent& event, RE::BSTEventSource<RE::TESTopicInfoEvent>* source) override;

    private:
        struct Line
        {
            RE::TESFormID speaker = 0;
            RE::TESFormID info = 0;
        };

        std::mutex _lock;
        std::vector<Line> _pending;

        bool _sinkRegistered = false;
        bool _haveNames = false;
        int _logged = 0;
        int _lines = 0;
        int _standInLines = 0;
        int _otherLines = 0; // lines not spoken by an actor: the radio stations and signals, which are most of them
        std::uint64_t _nextSummaryMs = 0;
    };
}
