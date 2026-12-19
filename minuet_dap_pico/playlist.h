// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Bunaudio (bunashimezy)
/*
 * Playlists (.m3u / .m3u8): the tracks are given as paths from the top of
 * the card without the leading '/', so music_path is "" while a playlist
 * plays ("" + "/" + entry is the file).
 */
#pragma once

#include <string>
#include <vector>

bool is_playlist_name(const std::string &name);
// false when the file cannot be read or lists no playable file
bool playlist_load(const std::string &file, std::vector<std::string> &tracks);
std::string path_dir(const std::string &path);  // "/A/b.flac" -> "/A"
std::string path_name(const std::string &path); // "/A/b.flac" -> "b.flac"
