#include "PluginCheck.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <set>

#include "core/game/GameUtils.h"

namespace fo4vrmp
{
    namespace
    {
        // Windows file names: "DLCCoast.esm" and "dlccoast.esm" are the same plugin
        std::string lowered(std::string_view text)
        {
            std::string out(text);
            std::ranges::transform(out, out.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            return out;
        }

        // the names in `from` that `in` hasn't, in `from`'s order
        std::vector<std::string> missingFrom(const std::vector<std::string>& from, const std::vector<std::string>& in)
        {
            std::set<std::string> have;
            for (const auto& name : in) {
                have.insert(lowered(name));
            }
            std::vector<std::string> out;
            for (const auto& name : from) {
                if (!have.contains(lowered(name))) {
                    out.push_back(name);
                }
            }
            return out;
        }

        std::string joined(const std::vector<std::string>& names)
        {
            std::string out;
            for (const auto& name : names) {
                out += out.empty() ? name : ", " + name;
            }
            return out;
        }

        // the first name and how many more, short enough for a notification
        std::string shortList(const std::vector<std::string>& names)
        {
            return names.size() == 1 ? names[0] : std::format("{} and {} more", names[0], names.size() - 1);
        }
    }

    std::vector<std::string> PluginCheck::loaded()
    {
        std::vector<std::string> out;
        const auto dataHandler = RE::TESDataHandler::GetSingleton();
        if (!dataHandler) {
            return out;
        }
        for (const auto* file : dataHandler->files) {
            // 0xFF: a file in the Data folder the game didn't load
            if (file && file->compileIndex != 0xFF) {
                out.emplace_back(file->GetFilename());
            }
        }
        return out;
    }

    void PluginCheck::dataLoaded()
    {
        _ours = loaded();
        _dataLoaded = true;
        logger::info("Plugins: this game has {} loaded: {}", _ours.size(), joined(_ours));
        for (auto& [player, remote] : _remotes) {
            if (!remote.compared) {
                compare(remote);
            }
        }
    }

    void PluginCheck::update(net::Session& session)
    {
        if (!_sendWanted || !_dataLoaded || !session.isConnected()) {
            return;
        }
        _sendWanted = false;
        if (_ours.size() > net::MAX_PLUGINS) {
            logger::warn("Plugins: this game has {} loaded, more than the {} a list carries: the rest aren't compared", _ours.size(), net::MAX_PLUGINS);
        }
        session.sendPluginList({ _ours });
        logger::info("Plugins: sent this game's {} to the other players", _ours.size());
    }

    void PluginCheck::applyRemote(const net::PlayerId player, const net::PluginList& list, const std::string& name)
    {
        auto& remote = _remotes[player];
        remote.name = name;
        remote.plugins = list.plugins;
        remote.compared = false;
        if (_dataLoaded) {
            compare(remote);
        }
    }

    void PluginCheck::compare(Remote& remote)
    {
        remote.compared = true;
        auto theyLack = missingFrom(_ours, remote.plugins);
        auto weLack = missingFrom(remote.plugins, _ours);
        if (remote.reported && theyLack == remote.theyLack && weLack == remote.weLack) {
            return;
        }
        remote.reported = true;
        remote.theyLack = theyLack;
        remote.weLack = weLack;

        if (theyLack.empty() && weLack.empty()) {
            logger::info("Plugins: {}'s game has the same {} plugins", remote.name, remote.plugins.size());
            return;
        }
        if (!theyLack.empty()) {
            logger::warn("Plugins: {}'s game lacks {} that this game has: {}", remote.name, theyLack.size(), joined(theyLack));
        }
        if (!weLack.empty()) {
            logger::warn("Plugins: this game lacks {} that {}'s game has: {}", weLack.size(), remote.name, joined(weLack));
        }
        logger::warn("Plugins: what comes from these (enemies, items, places) can be missing or out of step; a plugin that only changes looks is fine");

        if (!theyLack.empty()) {
            game::showNotification(std::format("FO4VR Multiplayer: {} lacks your {}", remote.name, shortList(theyLack)));
        }
        if (!weLack.empty()) {
            game::showNotification(std::format("FO4VR Multiplayer: you lack {}'s {}", remote.name, shortList(weLack)));
        }
    }

    void PluginCheck::forget(const net::PlayerId player)
    {
        _remotes.erase(player);
    }

    void PluginCheck::clear()
    {
        _remotes.clear();
        _sendWanted = true;
    }
}
