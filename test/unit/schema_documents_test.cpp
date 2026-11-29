// Tests for add_schema_documents of xb.

#include <xb/schema_documents.hpp>
#include <xb/schema_set.hpp>

#include <catch2/catch_test_macros.hpp>
#include <rapidcheck.h>

#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

  // A temporary directory that the destructor removes.
  class temp_dir {
  public:
    explicit temp_dir(const std::string& name)
        : path_(fs::temp_directory_path() / ("xb_schema_documents_" + name)) {
      fs::remove_all(path_);
      fs::create_directories(path_);
    }

    ~temp_dir() {
      std::error_code ignored;
      fs::remove_all(path_, ignored);
    }

    temp_dir(const temp_dir&) = delete;
    temp_dir&
    operator=(const temp_dir&) = delete;

    fs::path
    write(const std::string& name, const std::string& content) const {
      const auto path = path_ / name;
      fs::create_directories(path.parent_path());
      std::ofstream(path) << content;
      return path;
    }

    const fs::path&
    path() const {
      return path_;
    }

  private:
    fs::path path_;
  };

  std::string
  schema_text(const std::string& target_namespace, const std::string& body) {
    return "<?xml version=\"1.0\"?>\n"
           "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\""
           " targetNamespace=\"" +
           target_namespace + "\">\n" + body + "</xs:schema>\n";
  }

  std::string
  include_of(const std::string& location) {
    return "<xs:include schemaLocation=\"" + location + "\"/>\n";
  }

  std::string
  import_of(const std::string& ns, const std::string& location) {
    return "<xs:import namespace=\"" + ns + "\" schemaLocation=\"" + location +
           "\"/>\n";
  }

  std::size_t
  count_of(const std::vector<fs::path>& roots) {
    xb::schema_set schemas;
    xb::add_schema_documents(roots, schemas);
    return schemas.schemas().size();
  }

  // The names of the global elements of all documents that the roots give.
  // A document that is read two times gives its name two times.
  std::multiset<std::string>
  element_names_of(const std::vector<fs::path>& roots) {
    xb::schema_set schemas;
    xb::add_schema_documents(roots, schemas);
    std::multiset<std::string> names;
    for (const auto& s : schemas.schemas())
      for (const auto& e : s.elements())
        names.insert(e.name().local_name());
    return names;
  }

  // A graph of includes: includes[i][j] is true when file i includes file j.
  using include_graph = std::vector<std::vector<bool>>;

  // The files that the roots reach through includes, as the names of their
  // elements.  This is the reference for add_schema_documents.
  std::multiset<std::string>
  reachable_names(const include_graph& includes,
                  const std::vector<std::size_t>& roots) {
    std::set<std::size_t> reached;
    std::vector<std::size_t> to_visit(roots);
    while (!to_visit.empty()) {
      const auto file = to_visit.back();
      to_visit.pop_back();
      if (reached.insert(file).second) {
        for (std::size_t j = 0; j < includes.size(); ++j)
          if (includes[file][j]) to_visit.push_back(j);
      }
    }
    std::multiset<std::string> names;
    for (const auto file : reached)
      names.insert("e" + std::to_string(file));
    return names;
  }

  std::string
  file_name(std::size_t file) {
    return "f" + std::to_string(file) + ".xsd";
  }

  // Three spellings of one location: they name one file.
  std::string
  spelled_location(std::size_t file, int spelling) {
    const auto name = file_name(file);
    if (spelling == 0) {
      return name;
    } else if (spelling == 1) {
      return "./" + name;
    } else {
      return "sub/../" + name;
    }
  }

  // Writes file i with the element e<i> and its includes.
  std::vector<fs::path>
  write_graph(const temp_dir& dir, const include_graph& includes,
              const std::vector<int>& spellings) {
    const auto n = includes.size();
    fs::create_directories(dir.path() / "sub");
    std::vector<fs::path> paths;
    for (std::size_t i = 0; i < n; ++i) {
      std::string body;
      for (std::size_t j = 0; j < n; ++j)
        if (includes[i][j])
          body += include_of(spelled_location(j, spellings[i * n + j]));
      body += "<xs:element name=\"e" + std::to_string(i) + "\"/>\n";
      paths.push_back(dir.write(file_name(i), schema_text("urn:a", body)));
    }
    return paths;
  }

} // namespace

TEST_CASE("add_schema_documents: a root without dependencies", "[schema]") {
  temp_dir dir("single");
  const auto a = dir.write("a.xsd", schema_text("urn:a", ""));
  CHECK(count_of({a}) == 1);
}

TEST_CASE("add_schema_documents: an include is read", "[schema]") {
  temp_dir dir("include");
  const auto a = dir.write("a.xsd", schema_text("urn:a", include_of("b.xsd")));
  dir.write("b.xsd", schema_text("urn:a", ""));
  CHECK(count_of({a}) == 2);
}

TEST_CASE("add_schema_documents: a location is relative to the document that "
          "names it",
          "[schema]") {
  temp_dir dir("relative");
  const auto a =
      dir.write("a.xsd", schema_text("urn:a", include_of("sub/b.xsd")));
  dir.write("sub/b.xsd", schema_text("urn:a", include_of("c.xsd")));
  dir.write("sub/c.xsd", schema_text("urn:a", ""));
  CHECK(count_of({a}) == 3);
}

TEST_CASE("add_schema_documents: an import with a schemaLocation is read",
          "[schema]") {
  temp_dir dir("import");
  const auto a =
      dir.write("a.xsd", schema_text("urn:a", import_of("urn:b", "b.xsd")));
  dir.write("b.xsd", schema_text("urn:b", ""));
  xb::schema_set schemas;
  xb::add_schema_documents({a}, schemas);
  REQUIRE(schemas.schemas().size() == 2);
}

TEST_CASE("add_schema_documents: an include cycle reads each file one time",
          "[schema]") {
  temp_dir dir("cycle");
  const auto a = dir.write("a.xsd", schema_text("urn:a", include_of("b.xsd")));
  dir.write("b.xsd", schema_text("urn:a", include_of("./a.xsd")));
  CHECK(count_of({a}) == 2);
}

TEST_CASE("add_schema_documents: an import of a URL is ignored", "[schema]") {
  temp_dir dir("url");
  const auto a = dir.write(
      "a.xsd",
      schema_text("urn:a", import_of("urn:b", "http://example.com/b.xsd")));
  CHECK(count_of({a}) == 1);
}

TEST_CASE("add_schema_documents: a missing include is ignored", "[schema]") {
  temp_dir dir("missing");
  const auto a =
      dir.write("a.xsd", schema_text("urn:a", include_of("missing.xsd")));
  CHECK(count_of({a}) == 1);
}

TEST_CASE("add_schema_documents: a root that cannot be read is an error",
          "[schema]") {
  temp_dir dir("unreadable");
  const auto none = dir.path() / "none.xsd";
  xb::schema_set schemas;
  try {
    xb::add_schema_documents({none}, schemas);
    FAIL("no exception");
  } catch (const xb::unreadable_schema_file& e) {
    CHECK(std::string(e.what()).find(none.string()) != std::string::npos);
    CHECK(e.path() == none);
  }
}

TEST_CASE("add_schema_documents: a directory as a root is an error",
          "[schema]") {
  temp_dir dir("directory");
  xb::schema_set schemas;
  CHECK_THROWS_AS(xb::add_schema_documents({dir.path()}, schemas),
                  xb::unreadable_schema_file);
}

TEST_CASE("add_schema_documents: two roots that include one file read it one "
          "time",
          "[schema]") {
  temp_dir dir("shared");
  const auto a = dir.write("a.xsd", schema_text("urn:a", include_of("s.xsd")));
  const auto b = dir.write("b.xsd", schema_text("urn:a", include_of("s.xsd")));
  dir.write("s.xsd", schema_text("urn:a", ""));
  CHECK(count_of({a, b}) == 3);
}

TEST_CASE("add_schema_documents: a root that is also an include is read one "
          "time",
          "[schema]") {
  temp_dir dir("rootinclude");
  const auto a = dir.write("a.xsd", schema_text("urn:a", include_of("b.xsd")));
  const auto b = dir.write("b.xsd", schema_text("urn:a", ""));
  CHECK(count_of({a, b}) == 2);
}

// A named file that is on disk but that cannot be opened is an error: the
// location resolves, so the file is part of the schema.
TEST_CASE("add_schema_documents: an included file that cannot be read is an "
          "error",
          "[schema]") {
  temp_dir dir("lockedinclude");
  const auto a = dir.write("a.xsd", schema_text("urn:a", include_of("b.xsd")));
  const auto b = dir.write("b.xsd", schema_text("urn:a", ""));
  fs::permissions(b, fs::perms::none);
  const bool locked = !std::ifstream(b).is_open();
  if (locked) {
    xb::schema_set schemas;
    try {
      xb::add_schema_documents({a}, schemas);
      FAIL("no exception");
    } catch (const xb::unreadable_schema_file& e) {
      CHECK(e.path() == fs::canonical(b));
    }
  } else {
    WARN("The user can read a file without permissions; the test is skipped.");
  }
  fs::permissions(b, fs::perms::owner_all);
}

// Laws: for any graph of includes (with cycles, with a file that includes
// itself, and with several spellings of one location), the documents are
// the files that the roots reach, each file is read one time, and the order
// of the roots has no effect.
TEST_CASE("add_schema_documents: each reachable file is read one time",
          "[schema]") {
  CHECK(rc::check("any include graph", [] {
    const auto n = *rc::gen::inRange<std::size_t>(1, 7);
    const auto includes = *rc::gen::container<include_graph>(
        n,
        rc::gen::container<std::vector<bool>>(n, rc::gen::arbitrary<bool>()));
    const auto spellings =
        *rc::gen::container<std::vector<int>>(n * n, rc::gen::inRange(0, 3));
    const auto roots =
        *rc::gen::nonEmpty(rc::gen::container<std::vector<std::size_t>>(
            rc::gen::inRange<std::size_t>(0, n)));

    temp_dir dir("graph");
    const auto paths = write_graph(dir, includes, spellings);
    std::vector<fs::path> root_paths;
    for (const auto root : roots)
      root_paths.push_back(paths[root]);
    std::vector<fs::path> reversed(root_paths.rbegin(), root_paths.rend());

    const auto expected = reachable_names(includes, roots);
    RC_ASSERT(element_names_of(root_paths) == expected);
    RC_ASSERT(element_names_of(reversed) == expected);
  }));
}
