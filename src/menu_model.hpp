// What the main menu shows: the carousel cards and the games under the selected card. No drawing here.
#pragma once
#include <string>
#include <string_view>
#include <vector>

#include "library.hpp"
#include "store.hpp"

namespace op {

enum class Tab { All, Recent, Favorites };

/** One carousel card: all games / recent / favourites, or one system (tab All + sys code). */
struct View {
  Tab tab = Tab::All;
  std::string sys;
  bool operator==(const View&) const = default;
};

/** All, Recent, Favourites, then one card per system present in the library, in the systems table order. */
std::vector<View> carousel_views(const std::vector<Game>& library);

/** Index of `v` in `views`, or 0 when it is gone (e.g. the last game of a system was removed). */
size_t view_index(const std::vector<View>& views, const View& v);

/** Games for a card and a search text. Recent keeps play order, favourites keep the order they were added. */
std::vector<Game> visible_games(const std::vector<Game>& library, const Store& store, const View& v,
                                std::string_view query);

/** Number of games a card stands for (shown on the card). */
size_t view_count(const std::vector<Game>& library, const Store& store, const View& v);

}  // namespace op
