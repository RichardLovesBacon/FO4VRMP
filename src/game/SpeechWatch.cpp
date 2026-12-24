#include "SpeechWatch.h"

#include "game/AddressCheck.h"
#include "game/GameActors.h"

namespace RE
{
    // not in CommonLibF4: as other CommonLibF4 forks have it, for Fallout 4 1.10.163, whose IDs the VR Address
    // Library shares
    class TESTopicInfoEvent
    {
    public:
        enum class EventType : std::int32_t
        {
            kBegin = 0,
            kEnd = 1
        };

        NiPointer<TESObjectREFR> speakerRef; // 00
        void* callback; // 08, a BSTSmartPointer<REFREventCallbacks::IEventCallback>
        TESFormID topicInfoFormID; // 10
        EventType eventType; // 14
        std::uint32_t stage; // 18
    };

    static_assert(sizeof(TESTopicInfoEvent) == 0x20);
}

namespace fo4vrmp
{
    namespace
    {
        // the Address Library ID other CommonLibF4 forks have for the topic info events' source, not known to be
        // tested in VR
        constexpr std::uint64_t TOPIC_INFO_EVENT_SOURCE_ID = 617263;
        constexpr std::uint64_t GET_DISPLAY_FULL_NAME_ID = 1212056;
        // lines logged one by one before only counts are
        constexpr int LOG_FIRST_LINES = 60;
    }

    void SpeechWatch::registerSink()
    {
        if (_sinkRegistered) {
            return;
        }
        const auto found = haveAddressIds({ TOPIC_INFO_EVENT_SOURCE_ID, GET_DISPLAY_FULL_NAME_ID });
        _haveNames = found[1];
        if (!found[0]) {
            logger::warn("SpeechWatch: the game's spoken-line events aren't in the Address Library");
            return;
        }
        using source_t = RE::BSTEventSource<RE::TESTopicInfoEvent>* (*)();
        static REL::Relocation<source_t> getSource{ REL::ID(TOPIC_INFO_EVENT_SOURCE_ID) };
        const auto source = getSource();
        if (!source) {
            logger::warn("SpeechWatch: the game's spoken-line events aren't there");
            return;
        }
        source->RegisterSink(this);
        _sinkRegistered = true;
        logger::info("SpeechWatch: listening for spoken lines");
    }

    RE::BSEventNotifyControl SpeechWatch::ProcessEvent(const RE::TESTopicInfoEvent& event, RE::BSTEventSource<RE::TESTopicInfoEvent>*)
    {
        if (event.eventType == RE::TESTopicInfoEvent::EventType::kBegin) {
            const auto speaker = event.speakerRef.get();
            std::scoped_lock guard{ _lock };
            if (_pending.size() < 256) {
                _pending.push_back({ speaker ? speaker->GetFormID() : 0, event.topicInfoFormID });
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void SpeechWatch::update(const std::uint64_t nowMs)
    {
        std::vector<Line> lines;
        {
            std::scoped_lock guard{ _lock };
            lines.swap(_pending);
        }
        for (const auto& line : lines) {
            const auto form = line.speaker ? RE::TESForm::GetFormByID(line.speaker) : nullptr;
            const auto ref = form ? form->As<RE::TESObjectREFR>() : nullptr;
            // the radio's transmitters say lines too, hundreds every 30 s: counted, not logged
            if (!ref || !ref->As<RE::Actor>()) {
                ++_otherLines;
                continue;
            }
            ++_lines;
            const bool standIn = actors::isStandIn(line.speaker);
            if (standIn) {
                ++_standInLines;
            }
            if (_logged >= LOG_FIRST_LINES) {
                continue;
            }
            ++_logged;
            const char* name = ref && _haveNames ? ref->GetDisplayFullName() : nullptr;
            logger::info("SpeechWatch: {:08X} ({}){} says line {:08X}", line.speaker, name && *name ? name : "?", standIn ? ", the other player's stand-in," : "", line.info);
        }
        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_lines && _logged >= LOG_FIRST_LINES) {
                logger::info("SpeechWatch: {} lines spoken by actors in the last 30 s, {} of them by a stand-in ({} more by radios and other speakers)",
                    _lines,
                    _standInLines,
                    _otherLines);
            }
            _lines = 0;
            _otherLines = 0;
            _standInLines = 0;
        }
    }
}
