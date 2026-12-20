#pragma once
#include <string>
namespace xs {
// Optional pictures and data from TMDB (themoviedb.org) for the Inicio banner.
// The key is put in at build time (GitHub secret TMDB_API_KEY -> make TMDB_KEY=...),
// so no console needs any setup; sdmc:/config/xupertv-nx/tmdb.txt can override it.
// Without a key everything here is a no-op and the service's own pictures are used.
// "Este producto usa la API de TMDB, pero TMDB no lo respalda ni lo certifica."
struct TmdbInfo { std::string backdrop,poster,overview,year; double rating=0; };
bool tmdb_enabled();
// Blocking (a few KB per title); results are cached on the SD for 30 days.
bool tmdb_lookup(const std::string& title,bool series,TmdbInfo& out);
}
