#include "LibImpl.hpp"

int main() {
  using namespace archive;
  Selection files;
  if (!add(files, L"resources") || files.size() != 5 || add(files, L"resources") || files.size() != 5) return 1;
  if (write(files.front().path, files, {})) return 2;
  std::stop_source stop;
  stop.request_stop();
  if (write("existing.dat", files, stop.get_token())) return 3;
  auto bad        = files;
  bad.back().path = "missing";
  if (write("existing.dat", bad, {})) return 4;
  bad                  = files;
  bad.back().directory = L"../";
  if (write("existing.dat", bad, {})) return 5;
  bad.push_back(files.front());
  bad[files.size() - 1] = files.back();
  if (write("existing.dat", bad, {})) return 6;
  if (!write("packed.dat", files, {})) return 7;
  if (!write("packed.dat", files, {})) return 8;
  Selection single;
  if (
    !add(single, std::filesystem::absolute("resources/repeat.dnh"))
    || !single.front().directory.empty()
    || single.front().name != L"repeat.dnh"
  )
    return 9;
  Selection batch;
  Path      paths[]{"resources/empty", "missing-file", "resources/empty", "resources/test.png"};
  if (add_many(batch, paths) || batch.size() != 2 || batch[1].name != L"test.png") return 10;
  Selection trailing;
  if (!add(trailing, L"resources/") || trailing.size() != files.size() || trailing.front().directory != L"resources/")
    return 11;
  return 0;
}
