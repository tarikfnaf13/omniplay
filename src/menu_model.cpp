#include "menu_model.hpp"

#include <algorithm>
#include <unordered_map>

#include "systems.hpp"

namespace op {

std::vector<View> carousel_views(const std::vector<Game>& library) {
  std::vector<View> v = {{Tab::All, ""}, {Tab::Recent, ""}, {Tab::Favorites, ""}};
  for (const auto& s : all_systems()) {
    if (std::ranges::any_of(library, [&](const Game& g) { return g.system == s.code; }))
      v.push_back({Tab::All, std::string(s.code)});
  }
  return v;
}

size_t view_index(const std::vector<View>& views, const View& v) {
  auto it = std::ranges::find(views, v);
  return it == views.end() ? 0 : static_cast<size_t>(it - views.begin());
}

namespace {
// Recent / favourite entries are paths: use the library entry when there is one, else build it from the file name.
std::vector<Game> from_paths(const std::vector<Game>& library, const std::vector<std::string>& paths) {
  std::unordered_map<std::string_view, const Game*> by_path;
  for (const auto& g : library) by_path.emplace(g.path, &g);
  std::vector<Game> out;
  for (const auto& p : paths) {
    if (auto it = by_path.find(p); it != by_path.end()) {
      out.push_back(*it->second);
    } else if (Game g; game_from_path(p, g)) {
      out.push_back(std::move(g));
    }
  }
  return out;
}
}  // namespace

std::vector<Game> visible_games(const std::vector<Game>& library, const Store& store, const View& v,
                                std::string_view query) {
  std::vector<Game> games;
  switch (v.tab) {
    case Tab::Recent: games = from_paths(library, store.settings.recent); break;
    case Tab::Favorites: games = from_paths(library, store.settings.favorites); break;
    case Tab::All: games = library; break;
  }
  if (!v.sys.empty()) std::erase_if(games, [&](const Game& g) { return g.system != v.sys; });
  if (!query.empty()) std::erase_if(games, [&](const Game& g) { return !title_matches(g.title, query); });
  return games;
}

size_t view_count(const std::vector<Game>& library, const Store& store, const View& v) {
  return visible_games(library, store, v, "").size();
}

}  // namespace op
