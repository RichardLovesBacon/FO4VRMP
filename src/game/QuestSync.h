#pragma once

#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "net/Session.h"

namespace RE
{
    class TESQuestStageEvent;
}

namespace fo4vrmp
{
    /**
     * Shares quest progress: a stage a quest reaches in this game is set in the others'. Only quests the Pip-Boy
     * lists (a quest type other than none) are shared, and a stage is only set in a game where that quest is running
     * and hasn't got that far: a quest isn't started out of turn, nor sent back.
     *
     * Events may come on any thread; update and applyRemote run on the game thread.
     */
    class QuestSync : public RE::BSTEventSink<RE::TESQuestStageEvent>
    {
    public:
        // Listens for quest stages; call once the game's data is loaded
        void registerSink();

        // Sends the stages this game's quests reached since the last call
        void update(net::Session& session, std::uint64_t nowMs);

        // Another player's quest reached a stage
        void applyRemote(const net::QuestStage& stage, const std::string& from);

        // Forgets stages not yet sent, as on a load: those were the old session's
        void clear();

        RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent& event, RE::BSTEventSource<RE::TESQuestStageEvent>* source) override;

    private:
        struct Stage
        {
            RE::TESFormID quest = 0;
            std::uint16_t stage = 0;

            friend auto operator<=>(const Stage&, const Stage&) = default;
        };

        std::mutex _lock;
        std::vector<Stage> _pending;

        // stages set here for another player: their event isn't sent back
        std::set<Stage> _applying;

        bool _sinkRegistered = false;
        int _sent = 0;
        int _applied = 0;
        int _skipped = 0;
        int _detailLogged = 0;
        std::uint64_t _nextSummaryMs = 0;
    };
}
