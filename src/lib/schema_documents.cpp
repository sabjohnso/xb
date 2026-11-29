#include <xb/schema_documents.hpp>

#include <xb/expat_reader.hpp>
#include <xb/schema_parser.hpp>

#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <utility>

namespace xb {

  namespace {

    namespace fs = std::filesystem;

    bool
    is_file(const fs::path& path) {
      std::error_code ignored;
      return fs::is_regular_file(path, ignored);
    }

    std::string
    read_text(const fs::path& path) {
      std::ifstream file(path, std::ios::binary);
      if (file) {
        std::ostringstream text;
        text << file.rdbuf();
        return std::move(text).str();
      } else {
        throw unreadable_schema_file(path);
      }
    }

    // Adds documents to a schema_set.  It keeps the canonical path of each
    // file that it read.
    class document_loader {
    public:
      explicit document_loader(schema_set& schemas) : schemas_(schemas) {}

      void
      add_root(const fs::path& path) {
        if (is_file(path)) {
          add_file(path);
        } else {
          throw unreadable_schema_file(path);
        }
      }

    private:
      // `path` names a file.  The canonical path makes two paths of one file
      // (for example in an include cycle) read it one time.
      void
      add_file(const fs::path& path) {
        const auto canonical = fs::canonical(path);
        if (read_.insert(canonical).second) {
          expat_reader reader(read_text(canonical));
          auto parsed = schema_parser().parse(reader);
          add_dependencies(parsed, canonical.parent_path());
          schemas_.add(std::move(parsed));
        }
      }

      void
      add_dependencies(const schema& parsed, const fs::path& dir) {
        for (const auto& include : parsed.includes())
          add_if_file(dir / include.schema_location);
        for (const auto& import : parsed.imports())
          add_if_file(dir / import.schema_location);
      }

      // A location that is not a file on disk (an empty location gives the
      // directory) is ignored.
      void
      add_if_file(const fs::path& path) {
        if (is_file(path)) add_file(path);
      }

      std::set<fs::path> read_;
      schema_set& schemas_;
    };

  } // namespace

  void
  add_schema_documents(const std::vector<std::filesystem::path>& roots,
                       schema_set& schemas) {
    document_loader loader(schemas);
    for (const auto& root : roots)
      loader.add_root(root);
  }

} // namespace xb
