#pragma once
#include <string>
namespace xs {
// Channel logo from iptv-org (romfs/logos.tsv, made by tools/make_channel_logos.py).
// Empty when the name is unknown. The index loads on first use.
std::string channel_logo(const std::string& channel_name);
// Same normalisation as tools/make_channel_logos.py: ASCII, lower case, no "CO |" prefix,
// no (..)/[..], no quality tags, letters and digits only.
std::string logo_key(const std::string& channel_name);
}
