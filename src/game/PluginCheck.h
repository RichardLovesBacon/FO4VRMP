#pragma once

#include <map>
#include <string>
#include <vector>

#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Compares the plugins the players' games have loaded. Forms are shared by plugin and form ID (net::FormRef), so
     * what comes from a plugin one game lacks (enemies, items, Creation Club content) isn't there to sync. Each game
     * sends its list on linking and on each new player; a difference is logged and shown, once for each player.
     * Game thread only.
     */
    class PluginCheck
    {
    public:
        // The game's data is loaded: the list can be read
        void dataLoaded();

        // Send the list again (a player linked)
        void resend()
        {
            _sendWanted = true;
        }

        // Sends the list once it is wanted, the data is loaded and a player is linked
        void update(net::Session& session);

        // Another player's list: compared with this game's, now or once the data is loaded
        void applyRemote(net::PlayerId player, const net::PluginList& list, const std::string& name);

        // A player left: their list goes
        void forget(net::PlayerId player);
        void clear();

        // The plugins this game has loaded, by file name, in load order
        static std::vector<std::string> loaded();

    private:
        struct Remote
        {
            std::string name;
            std::vector<std::string> plugins;
            bool compared = false;
            // what was reported last, so a list sent again with no change isn't reported again
            std::vector<std::string> theyLack;
            std::vector<std::string> weLack;
            bool reported = false;
        };

        void compare(Remote& remote);

        bool _dataLoaded = false;
        bool _sendWanted = true;
        std::vector<std::string> _ours;
        std::map<net::PlayerId, Remote> _remotes;
    };
}
