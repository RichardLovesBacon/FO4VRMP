#include "QuestSync.h"

#include <format>

#include "core/game/Console.h"
#include "core/game/GameUtils.h"
#include "game/AddressCheck.h"
#include "game/FormRefs.h"

namespace RE
{
    // not in CommonLibF4: as other CommonLibF4 forks have it, for Fallout 4 1.10.163, whose IDs the VR Address
    // Library shares
    class TESQuestStageEvent
    {
    public:
        void*         callback;     // 00, a BSTSmartPointer<REFREventCallbacks::IEventCallback>
        TESFormID     questFormID;  // 08
        std::uint16_t stageID;      // 0C
        std::uint8_t  itemID;       // 0E
    };
    static_assert(sizeof(TESQuestStageEvent) == 0x10);
}

namespace fo4vrmp
{
    namespace
    {
        // the Address Library ID other CommonLibF4 forks have for the quest stage events' source, not known to be
        // tested in VR
        constexpr std::uint64_t QUEST_STAGE_EVENT_SOURCE_ID = 540905;
        // QUEST_DATA::flags: the quest is running
        constexpr std::uint16_t QUEST_RUNNING = 0x0001;
        // stages logged one by one, each way, before only counts are
        constexpr int LOG_FIRST_STAGES = 40;

        RE::TESQuest* questOf(const RE::TESFormID id)
        {
            const auto form = id ? RE::TESForm::GetFormByID(id) : nullptr;
            return form ? form->As<RE::TESQuest>() : nullptr;
        }

        std::string nameOf(RE::TESQuest* quest)
        {
            const char* name = quest->GetFullName();
            if (name && *name) {
                return name;
            }
            const char* editorId = quest->formEditorID.c_str();
            return editorId && *editorId ? editorId : std::format("{:08X}", quest->GetFormID());
        }
    }

    void QuestSync::registerSink()
    {
        if (_sinkRegistered) {
            return;
        }
        if (!haveAddressIds({ QUEST_STAGE_EVENT_SOURCE_ID })[0]) {
            logger::warn("QuestSync: the game's quest stage events aren't in the Address Library, so your quest progress isn't shared (theirs still is)");
            return;
        }
        using source_t = RE::BSTEventSource<RE::TESQuestStageEvent>* (*)();
        static REL::Relocation<source_t> getSource{ REL::ID(QUEST_STAGE_EVENT_SOURCE_ID) };
        const auto source = getSource();
        if (!source) {
            logger::warn("QuestSync: the game's quest stage events aren't there, so your quest progress isn't shared (theirs still is)");
            return;
        }
        source->RegisterSink(this);
        _sinkRegistered = true;
        logger::info("QuestSync: listening for quest stages");
    }

    RE::BSEventNotifyControl QuestSync::ProcessEvent(const RE::TESQuestStageEvent& event, RE::BSTEventSource<RE::TESQuestStageEvent>*)
    {
        std::scoped_lock guard{ _lock };
        if (_pending.size() < 256) {
            _pending.push_back({ event.questFormID, event.stageID });
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void QuestSync::update(net::Session& session, const std::uint64_t nowMs)
    {
        std::vector<Stage> stages;
        {
            std::scoped_lock guard{ _lock };
            stages.swap(_pending);
        }
        for (const auto& stage : stages) {
            if (_applying.erase(stage)) {
                continue; // set here for another player: theirs already
            }
            const auto quest = questOf(stage.quest);
            const auto ref = quest ? forms::refOf(stage.quest) : std::nullopt;
            if (!quest || !ref) {
                continue;
            }
            const bool listed = quest->data.questType != 0;
            if (_detailLogged < LOG_FIRST_STAGES) {
                ++_detailLogged;
                logger::info("QuestSync: '{}' ({}) reached stage {} here (type {}, flags {:04X}){}",
                    nameOf(quest),
                    forms::describe(*ref),
                    stage.stage,
                    quest->data.questType,
                    quest->data.flags,
                    listed ? ": sent" : ": not a Pip-Boy quest, not sent");
            }
            if (!listed) {
                continue;
            }
            session.sendQuestStage({ *ref, stage.stage });
            ++_sent;
        }

        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_sent || _applied || _skipped) {
                logger::info("QuestSync: in the last 30 s: {} quest stages sent, {} of other players' set here, {} left alone", _sent, _applied, _skipped);
            }
            _sent = 0;
            _applied = 0;
            _skipped = 0;
        }
    }

    void QuestSync::applyRemote(const net::QuestStage& stage, const std::string& from)
    {
        const auto form = forms::lookup(stage.quest);
        const auto quest = form ? form->As<RE::TESQuest>() : nullptr;
        const char* why = nullptr;
        if (!quest) {
            why = "isn't in this game";
        } else if (quest->data.questType == 0) {
            why = "isn't a Pip-Boy quest";
        } else if (!(quest->data.flags & QUEST_RUNNING)) {
            why = "isn't running here";
        } else if (stage.stage <= quest->currentStage) {
            why = "is already that far here";
        }
        const auto name = quest ? nameOf(quest) : forms::describe(stage.quest);
        if (why) {
            ++_skipped;
            if (_detailLogged < LOG_FIRST_STAGES) {
                ++_detailLogged;
                logger::info("QuestSync: {}'s '{}' reached stage {}, but it {}: left alone", from, name, stage.stage, why);
            }
            return;
        }
        const auto id = quest->GetFormID();
        _applying.insert({ id, stage.stage });
        game::console::executeCommand(std::format("SetStage {:08X} {}", id, stage.stage));
        ++_applied;
        logger::info("QuestSync: {}'s '{}' reached stage {}: set here, from stage {}", from, name, stage.stage, quest->currentStage);
        game::showNotification(std::format("{} moved '{}' on", from, name));
    }

    void QuestSync::clear()
    {
        std::scoped_lock guard{ _lock };
        _pending.clear();
        _applying.clear();
    }
}
