// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <cwctype>
#include <string>
#include <string_view>
namespace mp7::update {
namespace fs = std::filesystem;
inline bool ProtectedRoot(std::wstring name) {
  for(auto& c:name) c=static_cast<wchar_t>(std::towlower(c));
  return name==L"user" || name==L"play.bat" || name==L"default-game.txt";
}
inline bool SameFile(const fs::path& a,const fs::path& b) {
  std::error_code ec;
  if(!fs::is_regular_file(b,ec) || ec) return false;
  const auto na=fs::file_size(a,ec); if(ec) return false;
  const auto nb=fs::file_size(b,ec); if(ec || na!=nb) return false;
  std::ifstream x(a,std::ios::binary), y(b,std::ios::binary);
  if(!x || !y) return false;
  std::array<char,65536> u{},v{};
  while(x) {
    x.read(u.data(),u.size()); y.read(v.data(),v.size());
    auto n=x.gcount();
    if(n!=y.gcount() || !std::equal(u.begin(),u.begin()+n,v.begin())) return false;
  }
  return x.eof() && y.eof() && !x.bad() && !y.bad();
}
struct CopyReport { std::size_t copied=0,reused=0; };
inline bool CopyRelease(const fs::path& from,const fs::path& to,CopyReport& r,std::error_code& ec) {
  fs::create_directories(to,ec);
  if(ec) return false;
  for(fs::recursive_directory_iterator it(from,ec),end; !ec && it!=end; it.increment(ec)) {
    const auto source=it->path();
    if(it.depth()==0 && ProtectedRoot(source.filename().wstring())) {
      it.disable_recursion_pending();
      continue;
    }
    const auto dest=to/source.lexically_relative(from);
    const auto status=it->symlink_status(ec); if(ec) return false;
    const auto dst=fs::symlink_status(dest,ec);
    if(ec==std::errc::no_such_file_or_directory) ec.clear();
    if(ec) return false;
    if(fs::is_symlink(status) || fs::is_symlink(dst)) {
      ec=std::make_error_code(std::errc::invalid_argument); return false;
    }
    if(fs::is_directory(status)) fs::create_directories(dest,ec);
    else if(fs::is_regular_file(status)) {
      if(SameFile(source,dest)) ++r.reused;
      else if(fs::copy_file(source,dest,fs::copy_options::overwrite_existing,ec)) ++r.copied;
      else if(!ec) ec=std::make_error_code(std::errc::io_error);
    } else ec=std::make_error_code(std::errc::invalid_argument);
    if(ec) return false;
  }
  return !ec;
}
inline bool HasExtractedGame(const fs::path& user) {
  std::error_code ec;
  return fs::is_regular_file(user/"Game"/"sys"/"main.dol",ec) &&
         fs::is_regular_file(user/"Game"/"sys"/"boot.bin",ec);
}
inline bool HasShaderCache(const fs::path& user) {
  std::error_code ec;
  const auto dir=user/"Cache"/"Shaders", stamp=dir/"gp7-shaders.txt";
  if(!fs::is_regular_file(stamp,ec) || fs::file_size(stamp,ec)==0 || ec) return false;
  for(fs::directory_iterator it(dir,ec),end; !ec && it!=end; it.increment(ec)) {
    if(it->path()!=stamp && it->is_regular_file(ec) && fs::file_size(it->path(),ec)>0 && !ec)
      return true;
  }
  return false;
}
inline bool ReuseShaders(std::string_view before,std::string_view after,bool cache) {
  return cache && !after.empty() && before==after;
}
}
