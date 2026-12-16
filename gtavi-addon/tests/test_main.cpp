// ---------------------------------------------------------------------------
// Headless behavioural tests for the Restoration addon.
//
// Zero dependencies, same shape as the C# suite's Program.cs: a plain list of
// named tests, exit 0 when all pass. No game, no Kerosene, no ViceHook.
//
// Test names carry the C# test ids they answer, so the contract is greppable.
//
// Run:  cmake\test.bat
// ---------------------------------------------------------------------------

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include "addon_core.h"
#include "data/model_catalog.h"
#include "fake_kerosene.h"
#include "fakes.h"
#include "features/clock.h"
#include "features/restoration.h"
#include "features/wallet.h"
#include "game/handle_table.h"
#include "game/native_gaps.h"
#include "game/road_probe.h"
#include "game/vicehook_game.h"
#include "kerosene/pages.h"
#include "kerosene/persistence.h"
#include "wiring.h"


// ---- tiny test framework ---------------------------------------------------

namespace {

int g_checks = 0;
std::vector<std::string> g_failures;
const char* g_current_test = "?";

struct TestCase {
    const char* name;
    void (*fn)();
};

std::vector<TestCase>& Registry() {
    static std::vector<TestCase> registry;
    return registry;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};

void Fail(const char* file, int line, const char* expr, const char* what) {
    char buffer[1024];
    std::snprintf(buffer, sizeof buffer, "  %s:%d: %s  [%s]", file, line, expr, what);
    g_failures.emplace_back(buffer);
}

std::string AsText(const char* text) { return text != nullptr ? std::string(text) : std::string(); }

// An economy fake lives here: only the wanted bribe needs it so far.
struct Economy final : gta6::ports::IEconomyService {
    int cash = 0;
    int spend_calls = 0;
    int credit_calls = 0;
    bool fail_spend = false;

    int Cash() override { return cash; }
    bool TrySpend(int amount, const char*) override {
        ++spend_calls;
        if (fail_spend || amount < 0 || cash < amount) return false;
        cash -= amount;
        return true;
    }
    gta6::ports::CreditResult Credit(int amount, const char*) override {
        ++credit_calls;
        if (fail_credit) return gta6::ports::CreditResult::WalletWriteFailed;
        if (credit_refused) return gta6::ports::CreditResult::Refused;
        if (amount <= 0) return gta6::ports::CreditResult::Refused;
        cash += amount;
        return gta6::ports::CreditResult::Credited;
    }
    bool IsCorrupt() const override { return corrupt; }
    gta6::ports::RefundResult Refund(int amount, const char*) override {
        ++refund_calls;
        if (amount <= 0) return gta6::ports::RefundResult::Refused;
        if (fail_refund) return gta6::ports::RefundResult::WalletWriteFailed;
        cash += amount;
        return gta6::ports::RefundResult::Refunded;
    }
    gta6::ports::RefundResult ReverseCredit(int amount, const char*) override {
        ++reverse_credit_calls;
        if (amount <= 0) return gta6::ports::RefundResult::Refused;
        if (fail_reverse_credit) return gta6::ports::RefundResult::WalletWriteFailed;
        if (cash < amount) return gta6::ports::RefundResult::Refused;
        cash -= amount;
        return gta6::ports::RefundResult::Refunded;
    }
    int refund_calls = 0;
    int reverse_credit_calls = 0;
    bool fail_refund = false;
    bool fail_credit = false;
    bool credit_refused = false;
    bool fail_reverse_credit = false;
    bool corrupt = false;
};

}  // namespace

#define CHECK(expr)                                                  \
    do {                                                             \
        ++g_checks;                                                  \
        if (!(expr)) Fail(__FILE__, __LINE__, #expr, g_current_test); \
    } while (0)

#define CHECK_EQ(actual, expected)                                                       \
    do {                                                                                 \
        ++g_checks;                                                                       \
        const auto check_a = (actual);                                                    \
        const auto check_b = (expected);                                                  \
        if (!(check_a == check_b)) Fail(__FILE__, __LINE__, #actual " == " #expected, g_current_test); \
    } while (0)

#define CHECK_STR(actual, expected)                                              \
    do {                                                                         \
        ++g_checks;                                                               \
        const std::string check_a = (actual);                                     \
        const std::string check_b = (expected);                                   \
        if (check_a != check_b) {                                                 \
            char buffer[512];                                                      \
            std::snprintf(buffer, sizeof buffer, "  got \"%s\", wanted \"%s\"",   \
                          check_a.c_str(), check_b.c_str());                      \
            Fail(__FILE__, __LINE__, "string mismatch", g_current_test);           \
            g_failures.emplace_back(buffer);                                      \
        }                                                                         \
    } while (0)

#define TEST(name)                                  \
    static void name();                             \
    static Registrar registrar_##name(#name, &name); \
    static void name()

// ---- helpers ---------------------------------------------------------------

namespace {

// A started instance backed by a fully wired fake world.
struct Rig {
    fake::FakeKerosene kerosene;
    fake::World world;
    Economy economy;
    gta6::addon::Instance instance;

    Rig() {
        world.services.economy = &economy;
        world.services.capabilities.economy = true;
        const int32_t status = instance.Init(&kerosene.api, world.services);
        (void)status;
    }

    gta6::features::Restoration& node() { return *instance.restoration(); }

    // Master on plus one feature switch, the way a player would do it.
    void enable(gta6::features::Switch which) {
        node().SetMaster(true);
        node().SetSwitch(which, true);
    }
};

// A started instance whose model table never loaded, for the "no data" branches.
struct NoDataRig {
    fake::FakeKerosene kerosene;
    fake::World world;
    Economy economy;
    gta6::addon::Instance instance;

    NoDataRig() {
        world.catalog.Clear();
        world.services.economy = &economy;
        world.services.capabilities.economy = true;
        const int32_t status = instance.Init(&kerosene.api, world.services);
        (void)status;
    }

    gta6::features::Restoration& node() { return *instance.restoration(); }
};

// ---- production wiring -----------------------------------------------------
// The rigs above inject fakes and call Init directly. That is the right shape
// for logic tests, and it is also the shape the game never runs: production
// calls Wiring::Build first (src/addon.cpp:54). Anything that proves startup,
// restart or on-disk state must use WiredRig, or it proves the fake.
std::string ScratchRoot(const char* name) {
    return std::string(GTAVI_SOURCE_DIR) + "\\build\\test-tmp\\" + name;
}

// Removes any previous run's scratch folder and returns its path.
std::string FreshScratch(const char* name) {
    namespace fs = std::filesystem;
    const std::string root = ScratchRoot(name);
    std::error_code ec;
    fs::remove_all(root, ec);
    return root;
}

void WriteFixtureFile(const std::string& path, const char* text) {
    std::FILE* f = std::fopen(path.c_str(), "wb");
    if (f == nullptr) return;
    const std::size_t n = std::strlen(text);
    if (n != 0 && std::fwrite(text, 1, n, f) != n) {
        std::fclose(f);
        return;
    }
    std::fclose(f);
}

// The same four rows the in-memory stand-in table carries, so the catalogue the
// ledger builds is identical under either rig. vehicles.txt sits two levels
// above the addon data folder, exactly as Kerosene installs it.
constexpr const char* kFixtureVehicles =
    "Super|cheetah\n"
    "Sports|sultan\n"
    "Motorcycles & Bicycles|bati\n"
    "Coupes & Sedans|tailgater\n";

std::string PrepareDataDir(const std::string& root) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const std::string dir = root + "\\addons\\com.classicgta.gtavi-restoration\\";
    fs::create_directories(dir, ec);
    WriteFixtureFile(root + "\\vehicles.txt", kFixtureVehicles);
    WriteFixtureFile(dir + "locations.csv", fake::kFixtureLocations);
    WriteFixtureFile(dir + "catalogue.csv", fake::kFixtureCatalogue);
    return dir;
}

// A started instance that reaches the same wiring production reaches: Kerosene
// grants a real folder, Wiring::Build installs FilePersistence, the real Wallet
// and the model table, and only then Instance::Init runs. `root` is passed in
// so a restart test can build a second rig over the first one's files.
struct WiredRig {
    explicit WiredRig(const std::string& root, bool prepare_data = true) {
        const std::string dir = prepare_data ? PrepareDataDir(root)
                                             : root + "\\addons\\com.classicgta.gtavi-restoration\\";
        kerosene.data_dir = dir;

        // Production hands Build a services struct with the three data slots
        // empty; only the game seam is populated.
        world.services.economy = nullptr;
        world.services.persistence = nullptr;
        world.services.catalog = nullptr;

        const gta6::ports::Services built = wiring.Build(&kerosene.api, world.services);
        instance.Init(&kerosene.api, built);
    }

    gta6::features::Restoration& node() { return *instance.restoration(); }

    fake::FakeKerosene kerosene;
    fake::World world;
    gta6::addon::Wiring wiring;
    gta6::addon::Instance instance;
};

std::string ReadWholeFile(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (f == nullptr) return {};
    std::string out;
    char buffer[4096];
    std::size_t n = 0;
    while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) out.append(buffer, n);
    std::fclose(f);
    return out;
}

// The brand rule: user-facing copy names the host generically (the F4 menu
// host, your host), never by its product name.
bool ContainsHostBrand(const std::string& text) {
    std::string lower = text;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return lower.find("kerosene") != std::string::npos;
}

std::vector<std::filesystem::path> UserFacingDocs() {
    namespace fs = std::filesystem;
    const fs::path repo = fs::path(GTAVI_SOURCE_DIR).parent_path();
    std::vector<fs::path> files;
    auto add_file = [&files](const fs::path& path) {
        if (fs::is_regular_file(path)) files.push_back(path);
    };
    auto add_md_dir = [&files](const fs::path& dir) {
        if (!fs::is_directory(dir)) return;
        for (const auto& entry : fs::directory_iterator(dir)) {
            if (entry.is_regular_file() && entry.path().extension() == ".md") {
                files.push_back(entry.path());
            }
        }
    };
    add_file(repo / "README.md");
    add_file(repo / "CHANGELOG.md");
    add_md_dir(repo / "docs");
    add_file(repo / "gtavi-addon" / "README.md");
    add_md_dir(repo / "gtavi-addon" / "docs");
    add_file(repo / "gtavi-addon" / "branding" / "README.md");
    add_file(repo / "gtavi-addon" / "branding" / "vice_neon.ini");
    add_file(repo / "gtavi-addon" / "data" / "leonida" / "catalogue.csv");
    add_file(repo / "gtavi-addon" / "data" / "leonida" / "locations.csv");
    return files;
}

// In user-facing docs two exact identifiers keep their real spelling so a user
// can grep the host log or set the documented environment variable. Everything
// else that names the host product is still caught.
bool ContainsHostBrandInDoc(const std::string& text) {
    std::string lower = text;
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    for (const char* allowed : {"kerosene_addon_init", "gtavi_kerosene_locations"}) {
        const std::string token(allowed);
        std::size_t pos = 0;
        while ((pos = lower.find(token, pos)) != std::string::npos) {
            lower.replace(pos, token.size(), "");
        }
    }
    return lower.find("kerosene") != std::string::npos;
}

void SeedLedger(gta6::features::GarageLedger& garage) {
    garage.RegisterGarage("garage.port_gellhorn", "Port Gellhorn Garage", 100.0f, -200.0f, 30.0f,
                          40.0f, 6, 30000);
    garage.RegisterVehicleModel("sultan", "Sultan", 60000, gta6::features::Category::Sports);
}

// The real Wallet over the in-memory persistence, so one file's write can be
// failed while the rest of the same purchase succeeds. That is the only way to
// reach the ledger-failed-but-refund-succeeded path.
struct LedgerRig {
    LedgerRig() {
        wallet.SetPersistence(&store);
        wallet.AddFunds(1000000);
        services.persistence = &store;
        services.economy = &wallet;
        garage = std::make_unique<gta6::features::GarageLedger>(services);
        SeedLedger(*garage);
    }

    std::unique_ptr<gta6::features::GarageLedger> MakeLedger() {
        auto ledger = std::make_unique<gta6::features::GarageLedger>(services);
        SeedLedger(*ledger);
        return ledger;
    }

    fake::Persistence store;
    gta6::features::Wallet wallet;
    gta6::ports::Services services;
    std::unique_ptr<gta6::features::GarageLedger> garage;
};

// A started instance whose in-memory persistence already holds files. Bytes
// must be in place before Init because startup reads them.
struct StoredRig {
    explicit StoredRig(const std::map<std::string, std::string>& files, int cash = 0) {
        world.persistence.files = files;
        economy.cash = cash;
        world.services.economy = &economy;
        world.services.capabilities.economy = true;
        const int32_t status = instance.Init(&kerosene.api, world.services);
        (void)status;
    }

    gta6::features::Restoration& node() { return *instance.restoration(); }

    fake::FakeKerosene kerosene;
    fake::World world;
    Economy economy;
    gta6::addon::Instance instance;
};

}  // namespace

// ---- identity --------------------------------------------------------------

TEST(Info_FillsRequiredFields) {
    gta6::addon::Instance instance;
    KeroseneAddonInfoV1 info{};
    CHECK_EQ(instance.Info(&info), static_cast<int32_t>(KEROSENE_OK));
    CHECK_EQ(info.abi_major, static_cast<uint32_t>(KEROSENE_ADDON_ABI_MAJOR));
    CHECK_STR(info.name, "Vice Restoration");
    CHECK_STR(info.id, gta6::addon::Instance::kId);
    CHECK_STR(info.version, "1.0.0");
}

TEST(Info_RejectsNullOut) {
    gta6::addon::Instance instance;
    CHECK_EQ(instance.Info(nullptr), static_cast<int32_t>(KEROSENE_BAD_ARG));
}

TEST(Info_IdIsValidAndStable) {
    gta6::addon::Instance instance;
    KeroseneAddonInfoV1 info{};
    instance.Info(&info);
    CHECK(std::strlen(info.id) > 0);
    for (const char* p = info.id; *p != '\0'; ++p) {
        const bool ok = (*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') ||
                        (*p >= '0' && *p <= '9') || *p == '.' || *p == '_' || *p == '-';
        CHECK(ok);
    }
    CHECK_STR(info.id, "com.classicgta.gtavi-restoration");
}

// ---- branding ---------------------------------------------------------------

// The theme is read by Kerosene from a .ini next to its own themes, and every
// image it names is resolved relative to that file. None of that is compiled
// in, so a renamed file or a dropped key would only show up as a stock-looking
// menu in game. This test is the contract: the pack is complete, it turns off
// every remaining Kerosene mark, and every image it points at is a real PNG.
TEST(Branding_ThemeReferencesExist) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::path(GTAVI_SOURCE_DIR) / "branding";
    const fs::path ini = dir / "vice_neon.ini";
    CHECK(fs::exists(ini));

    std::ifstream in(ini);
    CHECK(in.good());
    std::vector<std::pair<std::string, std::string>> kv;
    std::string line;
    while (std::getline(in, line)) {
        const auto first = line.find_first_not_of(" \t\r");
        if (first == std::string::npos) continue;
        if (line[first] == '#' || line[first] == ';') continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto trim = [](std::string s) {
            const auto b = s.find_first_not_of(" \t\r");
            const auto e = s.find_last_not_of(" \t\r");
            return b == std::string::npos ? std::string() : s.substr(b, e - b + 1);
        };
        kv.emplace_back(trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }
    const auto get = [&kv](const char* key) {
        for (const auto& pair : kv) {
            if (pair.first == key) return pair.second;
        }
        return std::string();
    };

    CHECK_STR(get("name").c_str(), "Vice Neon");
    for (const char* key : {"base", "accent", "accent2",
                            "banner_top", "banner_bottom", "panel", "text"}) {
        CHECK(!get(key).empty());
    }
    // Every remaining Kerosene visual must be off, or the menu still reads as
    // someone else's: its logo, site URL, version string and page-title art.
    CHECK_STR(get("show_site").c_str(), "0");
    CHECK_STR(get("show_version").c_str(), "0");
    CHECK_STR(get("page_title_images").c_str(), "0");

    unsigned char signature[8] = {};
    const unsigned char png[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    for (const char* key : {"logo_image", "banner_image", "background_image",
                            "selection_image", "description_image", "footer_image"}) {
        const std::string value = get(key);
        CHECK(!value.empty());
        if (value.empty()) continue;
        const fs::path image = dir / fs::path(value);
        CHECK(fs::exists(image));
        if (!fs::exists(image)) continue;
        std::ifstream file(image, std::ios::binary);
        file.read(reinterpret_cast<char*>(signature), sizeof signature);
        CHECK(file.gcount() == static_cast<std::streamsize>(sizeof signature));
        CHECK(std::memcmp(signature, png, sizeof png) == 0);
        CHECK(fs::file_size(image) > 1000u);
    }

    // Kerosene draws banner_image stretched across the menu header (~5.2:1 at
    // the default menu width) and logo_image centred over it at 70% of the
    // header height, capped at 80% of the menu width. Art drawn at another
    // ratio squashes the scene, and a logo wider than the cap shrinks; a
    // wordmark painted into the banner lands under the centred logo (the
    // "VR over the title" defect). Pin both ratios.
    auto pngSize = [&dir, &get](const char* key, unsigned* w, unsigned* h) {
        const std::string value = get(key);
        if (value.empty()) return false;
        std::ifstream file(dir / fs::path(value), std::ios::binary);
        unsigned char head[24] = {};
        file.read(reinterpret_cast<char*>(head), sizeof head);
        if (file.gcount() != static_cast<std::streamsize>(sizeof head)) return false;
        auto be32 = [](const unsigned char* p) {
            return (unsigned(p[0]) << 24) | (unsigned(p[1]) << 16) | (unsigned(p[2]) << 8) | unsigned(p[3]);
        };
        *w = be32(head + 16);
        *h = be32(head + 20);
        return *w > 0 && *h > 0;
    };
    unsigned bw = 0, bh = 0, lw = 0, lh = 0;
    CHECK(pngSize("banner_image", &bw, &bh));
    CHECK(pngSize("logo_image", &lw, &lh));
    if (bw && bh) {
        const double aspect = double(bw) / double(bh);
        CHECK(aspect > 4.9 && aspect < 5.5);
    }
    if (lw && lh) {
        const double aspect = double(lw) / double(lh);
        // 0.088 * 0.70 * aspect * (9/16) <= 0.80 * 0.25  =>  aspect <= 5.77.
        CHECK(aspect > 3.0 && aspect < 5.7);
    }

    // Kerosene 0.10.2 reads theme_file, then forces Christmas when
    // holiday_2026 is absent. The installer must write the flag too or a fresh
    // install shows the stock Kerosene banner and palette.
    const std::string installer = ReadWholeFile(std::string(GTAVI_SOURCE_DIR) +
                                                "\\branding\\install-branding.ps1");
    CHECK(installer.find("holiday_2026=1") != std::string::npos);
}

// ---- host-neutral brand rule -----------------------------------------------

// User-facing docs, theme metadata and data comments describe the host
// generically ("F4 menu host", "<host>"). Historical gate records in
// one-shot-work/ and production/release/ quote raw log lines verbatim and are
// deliberately outside this guard.
TEST(Docs_HaveNoHostBrand) {
    const std::vector<std::filesystem::path> files = UserFacingDocs();

    // A missing list must not turn the guard into a silent green.
    CHECK(files.size() >= 10);
    for (const std::filesystem::path& path : files) {
        const std::string text = ReadWholeFile(path.string());
        CHECK(!text.empty());
        if (ContainsHostBrandInDoc(text)) {
            const std::string where = path.filename().string() + " names the host brand";
            Fail(__FILE__, __LINE__, "Docs_HaveNoHostBrand", where.c_str());
        }
    }
}

// A literal tab or backspace hiding in a command/path renders as garbage in
// rendered markdown and cannot be spotted by the brand check.
TEST(Docs_HaveNoControlCharacters) {
    const std::vector<std::filesystem::path> files = UserFacingDocs();
    CHECK(files.size() >= 10);
    for (const std::filesystem::path& path : files) {
        const std::string text = ReadWholeFile(path.string());
        CHECK(!text.empty());
        for (std::size_t i = 0; i < text.size(); ++i) {
            const unsigned char c = static_cast<unsigned char>(text[i]);
            bool ok = c == '\n';
            if (c == '\r') ok = (i + 1 < text.size() && text[i + 1] == '\n');
            if (!ok && c < 0x20) {
                char buffer[200];
                std::snprintf(buffer, sizeof buffer, "%s: control byte 0x%02X at %zu",
                              path.filename().string().c_str(), unsigned(c), i);
                Fail(__FILE__, __LINE__, "Docs_HaveNoControlCharacters", buffer);
                break;
            }
        }
    }
}

// ---- start-up --------------------------------------------------------------

TEST(Init_RefusesNullOrWrongAbi) {
    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(nullptr, fake::World{}.services),
             static_cast<int32_t>(KEROSENE_UNSUPPORTED_ABI));

    fake::FakeKerosene fake;
    fake.api.abi_major = KEROSENE_ADDON_ABI_MAJOR + 1;
    CHECK_EQ(instance.Init(&fake.api, fake::World{}.services),
             static_cast<int32_t>(KEROSENE_UNSUPPORTED_ABI));
    CHECK(!instance.started());
}

TEST(Init_CreatesOnePageWithTheDocumentedRows) {
    Rig rig;
    CHECK_EQ(rig.kerosene.menus.size(), static_cast<size_t>(1));
    if (!rig.kerosene.menus.empty()) CHECK_STR(rig.kerosene.menus[0].title, "Vice Restoration");

    const std::vector<std::string> expected = {
        "About", "Status",
        "Switches", "Restoration Enabled", "Instant Car Theft",
        "Classic Wanted + Pay 'n' Spray", "Pocket Arsenal + Safe-Zone",
        "Actions", "Grant Pocket Arsenal", "Pay 'n' Spray Bribe ($500)",
        "World", "Set Morning (07:00)", "Set Sunset (19:00)",
        "Garages", "Garage Status",
        "Buy Port Gellhorn Garage ($30,000)",
        "Buy Leonida Keys Safehouse ($150,000)",
        "Buy Grassrivers Garage ($34,900)",
        "Buy Vehicle", "Call Personal Vehicle", "Store Personal Vehicle",
        "Save Current Vehicle", "Pay Insurance Claim",
        "Blackjack", "Hand", "Deal $100 Hand", "Deal $500 Hand",
        "Hit", "Stand", "Double Down",
        "Stocks", "Market", "Buy 10 Shares Of", "Sell 10 Shares Of First",
        "Advance Market Tick",
        "Mod Wallet", "Balance", "Add $100,000 To Wallet", "Add $1,000,000 To Wallet",
        "Diagnostics", "Self-test",
    };
    CHECK(rig.kerosene.ItemLabelsInOrder() == expected);
    CHECK_EQ(rig.kerosene.CountKind(fake::ItemKind::Info), 5);
    CHECK_EQ(rig.kerosene.CountKind(fake::ItemKind::Toggle), 4);
    CHECK_EQ(rig.kerosene.CountKind(fake::ItemKind::List), 2);

    // The brand rule applies to what the menu prints, not only to the docs.
    for (const fake::ItemRecord& item : rig.kerosene.items) {
        if (ContainsHostBrand(item.label) || ContainsHostBrand(item.description)) {
            const std::string where = "page item names the host brand: " + item.label;
            Fail(__FILE__, __LINE__, "Init_CreatesOnePageWithTheDocumentedRows", where.c_str());
        }
    }
}

TEST(Init_RegistersTickAndThreeEvents) {
    Rig rig;
    CHECK_EQ(rig.instance.tick_registered(), 1);
    CHECK_EQ(rig.instance.subscription_count(), 3);
}

TEST(Init_RefusesWhenPageCannotBeCreated) {
    fake::FakeKerosene fake;
    fake.fail_menu_create = true;
    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&fake.api, fake::World{}.services),
             static_cast<int32_t>(KEROSENE_ERROR));
    CHECK(!instance.started());
}

TEST(Shutdown_ThenInitAgainIsClean) {
    Rig rig;
    rig.instance.Shutdown();
    CHECK(!rig.instance.started());
    fake::FakeKerosene second;
    CHECK_EQ(rig.instance.Init(&second.api, rig.world.services), static_cast<int32_t>(KEROSENE_OK));
    CHECK(rig.instance.started());
}

// ---- switches and gating ---------------------------------------------------

TEST(MasterOnAlone_EnablesNoEffect) {
    Rig rig;
    rig.node().SetMaster(true);
    CHECK(rig.node().state().master);
    CHECK_EQ(rig.node().state().EffectsOnCount(), 0);
}

TEST(MasterOff_ClearsEverySwitchAndStopsModules) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.node().SetSwitch(gta6::features::Switch::Wanted, true);
    CHECK_EQ(rig.node().state().EffectsOnCount(), 2);

    rig.node().SetMaster(false);
    CHECK_EQ(rig.node().state().EffectsOnCount(), 0);
    // EffectsOnCount() short-circuits on master, so it cannot prove the switch
    // array was actually cleared. Assert the raw flags: a stale switch would
    // silently re-arm the moment master came back on.
    for (int i = 0; i < static_cast<int>(gta6::features::Switch::_Count); ++i) {
        CHECK(!rig.node().state().switches[i]);
    }
    CHECK(!rig.node().car_theft().instant_unlock());
    CHECK(!rig.node().wanted().classic_cooldown_enabled());
}

TEST(MasterOff_TicksPerformNoNativeWork) {
    Rig rig;
    rig.world.vehicle.target = 55;
    rig.node().SetMaster(false);
    rig.node().SlowTick(1000);
    CHECK_EQ(rig.world.vehicle.target_calls, 0);
}

TEST(BlockReason_OnlineFailsClosed) {
    Rig rig;
    rig.node().SetMaster(true);
    rig.world.player.online = true;
    CHECK_STR(AsText(rig.node().BlockReason()), "Online session: disabled by design");
}

TEST(BlockReason_MasterOffIsTheFirstReason) {
    Rig rig;
    CHECK_STR(AsText(rig.node().BlockReason()), "master switch is off");
}

TEST(BlockReason_ReportsPauseCutsceneAndLoading) {
    Rig rig;
    rig.node().SetMaster(true);
    rig.world.player.paused = true;
    CHECK_STR(AsText(rig.node().BlockReason()), "game paused");
    rig.world.player.paused = false;
    rig.world.player.cutscene = true;
    CHECK_STR(AsText(rig.node().BlockReason()), "cutscene");
    rig.world.player.cutscene = false;
    rig.world.player.loading = true;
    CHECK_STR(AsText(rig.node().BlockReason()), "loading");
    rig.world.player.loading = false;
    CHECK(rig.node().BlockReason() == nullptr);
}

// ---- A. car theft  (C# 117, 118, 119, 136) ---------------------------------

TEST(Theft_117_UnlocksDisablesAlarmPacifies_ThenLatchesPerHandle) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.world.vehicle.target = 5;
    rig.world.vehicle.locked = true;

    rig.node().SlowTick(1000);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 1);
    CHECK_EQ(rig.world.vehicle.alarm_calls, 1);
    CHECK_EQ(rig.world.vehicle.pacify_calls, 1);
    CHECK_EQ(rig.world.vehicle.last_pacified, 5);
    CHECK_EQ(rig.node().car_theft().unlocked_count(), 1);

    // Re-locking the same car must NOT produce a second unlock.
    rig.world.vehicle.locked = true;
    rig.node().SlowTick(1250);
    rig.node().SlowTick(1500);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 1);
    CHECK_EQ(rig.node().car_theft().unlocked_count(), 1);
}

TEST(Theft_118_OnlineSession_PerformsZeroAdapterCalls) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.world.vehicle.target = 5;
    rig.world.player.online = true;

    rig.node().SlowTick(1000);
    CHECK_EQ(rig.world.vehicle.target_calls, 0);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 0);
}

TEST(Theft_119_CutsceneOrPause_PerformsZeroAdapterCalls) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.world.vehicle.target = 5;

    rig.world.player.cutscene = true;
    rig.node().SlowTick(1000);
    rig.world.player.cutscene = false;
    rig.world.player.paused = true;
    rig.node().SlowTick(1250);

    CHECK_EQ(rig.world.vehicle.target_calls, 0);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 0);
}

TEST(Theft_OwnVehicleIsNeverATheftTarget) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.world.vehicle.target = 7;
    rig.world.vehicle.player_vehicle = 7;

    rig.node().SlowTick(1000);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 0);
}

TEST(Theft_FailedUnlock_RetriesTheSameHandle) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.world.vehicle.target = 9;
    rig.world.vehicle.locked = true;
    rig.world.vehicle.unlock_result = 0;  // refuse

    rig.node().SlowTick(1000);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 1);
    CHECK_EQ(rig.node().car_theft().unlocked_count(), 0);

    // The latch must not advance on failure, so the next tick tries again.
    rig.node().SlowTick(1250);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 2);
}

TEST(Theft_UnlockedVehicleIsNotUnlockedAgain) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.world.vehicle.target = 3;
    rig.world.vehicle.locked = false;

    rig.node().SlowTick(1000);
    CHECK_EQ(rig.world.vehicle.unlock_calls, 0);
}

// ---- B. wanted  (C# 120, 121, 122, 123, 124) ------------------------------

TEST(Wanted_120_CooldownClearsStarsAndHeat_AndSpottedResetsTimer) {
    Rig rig;
    rig.enable(gta6::features::Switch::Wanted);
    rig.world.player.wanted = 3;

    rig.node().SlowTick(1000);   // anchor
    rig.node().SlowTick(11000);  // 10 s hidden
    CHECK_EQ(rig.world.player.set_wanted_calls, 0);
    CHECK_EQ(rig.node().wanted().accumulated_hidden_ms(), 10000);

    rig.world.player.police_spotting = true;
    rig.node().SlowTick(12000);
    rig.world.player.police_spotting = false;
    CHECK_EQ(rig.node().wanted().accumulated_hidden_ms(), 0);

    rig.node().SlowTick(13000);  // re-anchor
    rig.node().SlowTick(33000);  // full 20 s
    CHECK_EQ(rig.world.player.set_wanted_calls, 1);
    CHECK_EQ(rig.world.player.clear_heat_calls, 1);
    CHECK_EQ(rig.world.player.wanted, 0);
}

TEST(Wanted_121_PausePausesTimerWithoutReset_AndWrapReanchors) {
    Rig rig;
    rig.enable(gta6::features::Switch::Wanted);
    rig.world.player.wanted = 2;

    rig.node().SlowTick(1000);
    rig.node().SlowTick(11000);  // 10 s

    rig.world.player.paused = true;
    rig.node().SlowTick(41000);  // 30 s paused: discarded
    CHECK_EQ(rig.node().wanted().accumulated_hidden_ms(), 10000);
    CHECK(!rig.node().wanted().timer_anchored());
    rig.world.player.paused = false;

    // Clock wrap must re-anchor rather than freeze or fire.
    rig.node().SlowTick(90000);
    rig.node().SlowTick(100);
    CHECK_EQ(rig.world.player.set_wanted_calls, 0);

    rig.node().SlowTick(10100);  // completes the remaining 10 s
    CHECK_EQ(rig.world.player.set_wanted_calls, 1);
}

TEST(Wanted_122_BribeChargesCashAndClearsStarsAndHeat) {
    Rig rig;
    rig.enable(gta6::features::Switch::Wanted);
    rig.world.player.wanted = 4;
    rig.economy.cash = 1200;

    CHECK(rig.node().wanted().TryPayNSprayBribe());
    CHECK_EQ(rig.economy.cash, 700);
    CHECK_EQ(rig.world.player.wanted, 0);
    CHECK_EQ(rig.world.player.clear_heat_calls, 1);
    CHECK(rig.world.notify.Showed("Wanted & Heat cleared"));
}

TEST(Wanted_123_BribeInsufficientFundsRejected) {
    Rig rig;
    rig.enable(gta6::features::Switch::Wanted);
    rig.world.player.wanted = 3;
    rig.economy.cash = 200;

    CHECK(!rig.node().wanted().TryPayNSprayBribe());
    CHECK_EQ(rig.economy.cash, 200);
    CHECK_EQ(rig.world.player.wanted, 3);
    CHECK_EQ(rig.world.player.clear_heat_calls, 0);
    CHECK(rig.world.notify.Showed("Insufficient"));
}

TEST(Wanted_124_OnlineSession_PerformsZeroCalls) {
    Rig rig;
    rig.enable(gta6::features::Switch::Wanted);
    rig.world.player.wanted = 3;
    rig.world.player.online = true;

    rig.node().SlowTick(1000);
    CHECK(!rig.node().wanted().TryPayNSprayBribe());
    CHECK_EQ(rig.world.player.set_wanted_calls, 0);
    CHECK_EQ(rig.world.player.clear_heat_calls, 0);
    CHECK_EQ(rig.economy.spend_calls, 0);
}

TEST(Wanted_NoStarsBribeIsRefusedWithAMessage) {
    Rig rig;
    rig.enable(gta6::features::Switch::Wanted);
    rig.world.player.wanted = 0;
    CHECK(!rig.node().wanted().TryPayNSprayBribe());
    CHECK(rig.world.notify.Showed("No active wanted level"));
}

// ---- C. arsenal  (C# 01-12, 91, 97, 104, 105, 137, 138) -------------------

TEST(Arsenal_06_InteriorStripRestoresTheHeldWeapon) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.catalog = {100, 200};
    rig.world.weapon.owned = {200};
    rig.world.weapon.current = 200;  // carbine in hand

    rig.node().SlowTick(1000);  // outdoors: remembers 200
    CHECK_EQ(rig.node().arsenal().last_equipped_weapon(), static_cast<uint64_t>(200));

    rig.world.weapon.interior = 42;
    rig.world.weapon.current = 0;  // stripped on entry
    rig.node().SlowTick(1250);

    CHECK_EQ(rig.world.weapon.select_calls, 1);
    CHECK_EQ(rig.world.weapon.current, static_cast<uint64_t>(200));
    CHECK_EQ(rig.node().arsenal().restore_log_count(), 1);
    CHECK_EQ(rig.node().arsenal().last_restored_weapon(), 200);
}

TEST(Arsenal_07_ConfiscatedWeaponIsNotRestoredOrReGranted) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.catalog = {200};
    rig.world.weapon.owned = {200};
    rig.world.weapon.current = 200;

    rig.node().SlowTick(1000);
    rig.world.weapon.owned.clear();  // a mission took it
    rig.world.weapon.interior = 42;
    rig.world.weapon.current = 0;
    rig.node().SlowTick(1250);

    CHECK_EQ(rig.world.weapon.select_calls, 0);
    CHECK_EQ(rig.world.weapon.give_calls, 0);
}

TEST(Arsenal_08_SlowTickRespectsTheThrottle) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.interior = 42;

    rig.node().SlowTick(1000);
    rig.node().SlowTick(1100);
    rig.node().SlowTick(1199);
    const int after_three = rig.world.weapon.equip_allow_writes_true;
    rig.node().SlowTick(1200);

    CHECK_EQ(after_three, 1);
    CHECK_EQ(rig.world.weapon.equip_allow_writes_true, 2);
}

TEST(Arsenal_09_ClockWrapDoesNotFreezeTheThrottle) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.interior = 42;

    rig.node().SlowTick(50000);
    rig.node().SlowTick(100);
    CHECK_EQ(rig.world.weapon.equip_allow_writes_true, 2);
}

TEST(Arsenal_10_ProtagonistSwitchResetsTrackedWeapon) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.catalog = {200};
    rig.world.weapon.owned = {200};
    rig.world.weapon.current = 200;

    rig.node().SlowTick(1000);
    CHECK_EQ(rig.node().arsenal().last_equipped_weapon(), static_cast<uint64_t>(200));

    // The incoming protagonist holds nothing: their own weapon state replaces
    // the outgoing one, so the memory must not carry across.
    rig.world.player.handle = 2;
    rig.world.weapon.current = 0;
    rig.node().SlowTick(1250);

    CHECK_EQ(rig.node().arsenal().tracked_player_handle(), 2);
    CHECK_EQ(rig.node().arsenal().last_equipped_weapon(), static_cast<uint64_t>(0));
    // Nothing may be restored from the previous character's memory.
    CHECK_EQ(rig.world.weapon.select_calls, 0);
}

TEST(Arsenal_97_RetryWindowExpiresWhileArmed) {
    // C# test 97: the 8-tick window decays even while the player is still armed,
    // so a deliberate holster afterwards is respected instead of being undone.
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.owned = {200};
    rig.world.weapon.current = 200;  // stays armed
    rig.world.weapon.interior = 42;

    int t = 1000;
    for (int i = 0; i < 9; ++i) {
        rig.node().SlowTick(t);
        t += 250;
    }
    CHECK_EQ(rig.node().arsenal().retries_remaining(), 0);

    rig.world.weapon.current = 0;  // now deliberately holstered
    rig.node().SlowTick(t);
    CHECK_EQ(rig.world.weapon.select_calls, 0);
}

TEST(Arsenal_11_GrantDedupesSkipsUnarmedAndKeepsTheHeldWeapon) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.unarmed = 0;
    rig.world.weapon.catalog = {0, 100, 100, 200, 300};
    rig.world.weapon.owned = {100};
    rig.world.weapon.current = 100;

    const int granted = rig.node().arsenal().GrantPocketArsenal();
    CHECK_EQ(granted, 3);                                  // 100, 200, 300
    CHECK_EQ(rig.world.weapon.give_calls, 3);
    CHECK_EQ(rig.world.weapon.current, static_cast<uint64_t>(100));
    CHECK(rig.world.weapon.select_calls >= 1);
}

TEST(Arsenal_12_GrantIsIdempotentAndStopNeverRemovesWeapons) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.catalog = {100, 200, 300};

    CHECK_EQ(rig.node().arsenal().GrantPocketArsenal(), 3);
    CHECK_EQ(rig.node().arsenal().GrantPocketArsenal(), 3);
    CHECK_EQ(rig.world.weapon.owned.size(), static_cast<size_t>(6));  // given twice, never removed

    rig.node().SetMaster(false);  // Stop()
    CHECK_EQ(rig.world.weapon.owned.size(), static_cast<size_t>(6));
}

TEST(Arsenal_104_OutdoorsFastTickNeverTouchesCombatControls) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.interior = 0;

    rig.node().FastTick();
    rig.node().FastTick();
    CHECK_EQ(rig.world.weapon.combat_control_calls, 0);
    CHECK_EQ(rig.world.weapon.disable_firing_true, 0);
}

TEST(Arsenal_137_NeverForbidsWeaponEquipping_AcrossTransitions) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.catalog = {200};
    rig.world.weapon.owned = {200};

    // Interior, exterior, vehicle, toggle on/off, protagonist switch, stop.
    rig.world.weapon.interior = 42;
    rig.node().SlowTick(1000);
    rig.node().FastTick();
    rig.world.weapon.interior = 0;
    rig.node().SlowTick(1250);
    rig.world.player.in_vehicle = true;
    rig.node().SlowTick(1500);
    rig.world.player.in_vehicle = false;
    rig.node().SlowTick(1750);
    rig.node().SetSwitch(gta6::features::Switch::Arsenal, false);
    rig.node().SlowTick(2000);
    rig.world.player.handle = 3;
    rig.node().SlowTick(2250);
    rig.node().SetMaster(false);

    CHECK_EQ(rig.world.weapon.equip_allow_writes_false, 0);
    CHECK(rig.world.weapon.equip_allow_writes_true >= 2);
}

TEST(Arsenal_GrantRefusesWhenTheBuildHasNoBulkGrantNative) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.bulk_grant = false;
    rig.world.weapon.catalog = {100, 200};

    CHECK_EQ(rig.node().arsenal().GrantPocketArsenal(), 0);
    CHECK_EQ(rig.world.weapon.give_calls, 0);
    CHECK(rig.world.notify.Showed("unavailable"));
}

TEST(Arsenal_EquipAllowWriteIsCountedUnsupportedWhenTheNativeIsMissing) {
    Rig rig;
    rig.enable(gta6::features::Switch::Arsenal);
    rig.world.weapon.equip_allow = false;
    rig.world.weapon.interior = 42;

    rig.node().SlowTick(1000);
    CHECK_EQ(rig.world.weapon.equip_allow_writes_true, 0);
    CHECK(rig.node().arsenal().equip_allow_unsupported_writes() > 0);
    CHECK_EQ(rig.world.weapon.equip_allow_writes_false, 0);
}

// ---- events ----------------------------------------------------------------

TEST(Event_SpawnedAndTeleportedAreCounted) {
    Rig rig;
    KeroEntitySpawnedV1 spawned{};
    spawned.kind = KEROSENE_ENTITY_VEHICLE;
    spawned.model = 0x1234;
    rig.kerosene.FireEvent(KEROSENE_EVENT_ENTITY_SPAWNED, &spawned, sizeof spawned);

    KeroTeleportedV1 tp{};
    rig.kerosene.FireEvent(KEROSENE_EVENT_TELEPORTED, &tp, sizeof tp);

    CHECK_EQ(rig.node().state().spawns_seen, 1);
    CHECK_EQ(rig.node().state().teleports_seen, 1);
}

TEST(Event_UndersizedPayloadIsRefused) {
    Rig rig;
    KeroEntitySpawnedV1 spawned{};
    rig.kerosene.FireEvent(KEROSENE_EVENT_ENTITY_SPAWNED, &spawned, 4);
    CHECK_EQ(rig.node().state().spawns_seen, 0);
}

TEST(Event_EffectsOffStopsEverything) {
    Rig rig;
    rig.enable(gta6::features::Switch::CarTheft);
    rig.kerosene.FireEvent(KEROSENE_EVENT_EFFECTS_OFF, nullptr, 0);
    CHECK(!rig.node().state().master);
    CHECK_EQ(rig.node().state().EffectsOnCount(), 0);
}

// ---- rows ------------------------------------------------------------------

TEST(Row_SelfTestNotifiesAndLogsTheGapCount) {
    Rig rig;
    rig.kerosene.Press("Self-test");
    CHECK_EQ(rig.kerosene.notifications.size(), static_cast<size_t>(1));

    bool found = false;
    for (const std::string& line : rig.kerosene.logs) {
        if (line.find("ports 6/8 wired") != std::string::npos) found = true;
    }
    CHECK(found);
}

TEST(Row_BribeActionAnnouncesTheOutcome) {
    Rig rig;
    rig.enable(gta6::features::Switch::Wanted);
    rig.world.player.wanted = 2;
    rig.economy.cash = 1000;
    rig.kerosene.Press("Pay 'n' Spray Bribe ($500)");
    CHECK_EQ(rig.economy.cash, 500);
    CHECK_EQ(rig.world.player.wanted, 0);
}

TEST(Delivery_JobDoesNotTouchLedgerUntilUiTick) {
    // The worker fiber may wait for the model, so it publishes only a spawn
    // result. The UI fiber owns the ledger, the save and the notification.
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    rig.kerosene.defer_jobs = true;

    rig.kerosene.Press(gta6::kerosene::labels::kCallVehicle);
    CHECK_EQ(rig.kerosene.queued_jobs.size(), static_cast<size_t>(1));
    const auto* record = rig.node().garage().RecordAt(0);
    CHECK(record != nullptr);
    if (record != nullptr) CHECK_EQ(record->state, gta6::features::VehicleState::Stored);
    CHECK(!rig.node().garage().HasActiveOut());
    CHECK_EQ(rig.world.vehicle.spawn_calls, 0);

    // Worker finishes and returns a handle, but the ledger is still untouched.
    rig.kerosene.RunJobs();
    CHECK_EQ(rig.world.vehicle.spawn_calls, 1);
    record = rig.node().garage().RecordAt(0);
    if (record != nullptr) CHECK_EQ(record->state, gta6::features::VehicleState::Stored);
    CHECK(!rig.node().garage().HasActiveOut());

    // The next UI tick applies the completed result exactly once.
    rig.kerosene.RunTick(0.3);
    record = rig.node().garage().RecordAt(0);
    if (record != nullptr) CHECK_EQ(record->state, gta6::features::VehicleState::Out);
    CHECK(rig.node().garage().HasActiveOut());
    bool delivered = false;
    for (const std::string& message : rig.kerosene.notifications) {
        if (message.find("Mechanic delivered") != std::string::npos) delivered = true;
    }
    CHECK(delivered);
}

TEST(Delivery_ReinitDoesNotLetAnOldWorkerDeliverIntoTheNewSession) {
    // The old job captured the page pointer (or restoration pointer). After a
    // shutdown and re-init that memory describes a new session; a late worker
    // must not deliver a car into it.
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    rig.kerosene.defer_jobs = true;
    rig.kerosene.Press(gta6::kerosene::labels::kCallVehicle);
    CHECK_EQ(rig.kerosene.queued_jobs.size(), static_cast<size_t>(1));

    rig.instance.Shutdown();
    CHECK_EQ(rig.instance.Init(&rig.kerosene.api, rig.world.services),
             static_cast<int32_t>(KEROSENE_OK));
    const int spawns_before = rig.world.vehicle.spawn_calls;

    rig.kerosene.RunJobs();
    rig.kerosene.RunTick(0.3);
    CHECK_EQ(rig.world.vehicle.spawn_calls, spawns_before);
    CHECK(!rig.instance.restoration()->garage().HasActiveOut());
    const auto* record = rig.instance.restoration()->garage().RecordAt(0);
    CHECK(record != nullptr);
    if (record != nullptr) CHECK_EQ(record->state, gta6::features::VehicleState::Stored);
}

TEST(Delivery_LedgerReloadWhileJobPendingReleasesTheSpawnedCar) {
    // A reload replaces the record table and clears the reservation token. The
    // worker may still return a handle; the UI must refuse to commit it and
    // release the spawned entity rather than leaving an untracked car in world.
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    rig.kerosene.defer_jobs = true;
    rig.kerosene.Press(gta6::kerosene::labels::kCallVehicle);
    CHECK_EQ(rig.kerosene.queued_jobs.size(), static_cast<size_t>(1));
    CHECK(rig.node().garage().DeliveryPending());

    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Loaded);
    CHECK(!rig.node().garage().DeliveryPending());

    rig.kerosene.RunJobs();
    rig.kerosene.RunTick(0.3);
    CHECK_EQ(rig.world.vehicle.delete_calls, 1);
    CHECK(!rig.node().garage().HasActiveOut());
    const auto* record = rig.node().garage().RecordAt(0);
    CHECK(record != nullptr);
    if (record != nullptr) CHECK_EQ(record->state, gta6::features::VehicleState::Stored);
}

TEST(Delivery_ShutdownCancelsAQueuedWorkerBeforeItTouchesTheVehicle) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    rig.kerosene.defer_jobs = true;
    rig.kerosene.Press(gta6::kerosene::labels::kCallVehicle);
    CHECK_EQ(rig.kerosene.queued_jobs.size(), static_cast<size_t>(1));

    rig.instance.Shutdown();
    rig.kerosene.RunJobs();
    CHECK_EQ(rig.world.vehicle.spawn_calls, 0);
    CHECK_EQ(rig.world.vehicle.delete_calls, 0);
}

TEST(Blackjack_DealerNaturalResolvesBeforeTotals) {
    // Dealer 21 in two cards beats a player 21 made from three or more cards.
    // The public path settles a dealer natural at deal; this also pins the
    // ordinary player-natural and dealer-natural outcomes.
    Rig rig;
    rig.economy.cash = 1000;
    auto& bj = rig.node().blackjack();
    bj.ForceNextCard(1, gta6::features::Suit::Spades);
    bj.ForceNextCard(1, gta6::features::Suit::Clubs);
    bj.ForceNextCard(13, gta6::features::Suit::Hearts);
    bj.ForceNextCard(10, gta6::features::Suit::Diamonds);
    CHECK(bj.Deal(100));
    CHECK_EQ(bj.outcome(), gta6::features::Outcome::Push);
    CHECK_EQ(rig.economy.cash, 1000);

    // A lone dealer natural beats a non-natural player hand.
    Rig second;
    second.economy.cash = 1000;
    auto& other = second.node().blackjack();
    other.ForceNextCard(10, gta6::features::Suit::Spades);
    other.ForceNextCard(1, gta6::features::Suit::Clubs);
    other.ForceNextCard(9, gta6::features::Suit::Hearts);
    other.ForceNextCard(13, gta6::features::Suit::Diamonds);
    CHECK(other.Deal(100));
    CHECK_EQ(other.outcome(), gta6::features::Outcome::DealerWins);
    CHECK_EQ(second.economy.cash, 900);

    // Direct rule test: dealer natural (A,K) beats a player 3-card 21 (7,7,7).
    gta6::features::Hand player;
    player.AddCard(gta6::features::Card{7, gta6::features::Suit::Spades});
    player.AddCard(gta6::features::Card{7, gta6::features::Suit::Hearts});
    player.AddCard(gta6::features::Card{7, gta6::features::Suit::Clubs});
    gta6::features::Hand dealer;
    dealer.AddCard(gta6::features::Card{1, gta6::features::Suit::Diamonds});
    dealer.AddCard(gta6::features::Card{13, gta6::features::Suit::Spades});
    CHECK_EQ(gta6::features::Blackjack::ResolveOutcome(player, dealer),
             gta6::features::Outcome::DealerWins);
}

TEST(Blackjack_HandStorageRefusesTheThirteenthCard) {
    gta6::features::Hand hand;
    for (int i = 0; i < gta6::features::Hand::kMaxCards; ++i) {
        CHECK(hand.AddCard(gta6::features::Card{2, gta6::features::Suit::Clubs}));
    }
    CHECK_EQ(hand.count, gta6::features::Hand::kMaxCards);
    CHECK(!hand.AddCard(gta6::features::Card{2, gta6::features::Suit::Clubs}));
    CHECK_EQ(hand.count, gta6::features::Hand::kMaxCards);
}

TEST(Row_CallVehicleDeliversThroughAJob) {
    // Delivery loads a model and waits for it, so the row must hand the work to
    // Kerosene's worker and apply the result on the UI tick. The fake can defer
    // the job, so this fails if the row calls the engine directly or applies the
    // result off the UI fiber.
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    rig.kerosene.defer_jobs = true;
    const int before = rig.kerosene.jobs;

    rig.kerosene.Press(gta6::kerosene::labels::kCallVehicle);
    CHECK_EQ(rig.kerosene.jobs, before + 1);
    CHECK_EQ(rig.kerosene.queued_jobs.size(), static_cast<size_t>(1));
    rig.kerosene.RunJobs();
    rig.kerosene.RunTick(0.3);

    bool delivered = false;
    for (const std::string& message : rig.kerosene.notifications) {
        if (message.find("Mechanic delivered") != std::string::npos) delivered = true;
    }
    CHECK(delivered);

    // The refusal cause is still named before any job is posted.
    NoDataRig no_data;
    no_data.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "VEH=garage.port_gellhorn|0|sultan|Stored|Shared|0\n"
        "RECORD_COUNT=3\nEND_OF_FILE\n";
    CHECK_EQ(no_data.node().garage().LoadState(), gta6::features::LoadOutcome::Loaded);
    no_data.kerosene.Press(gta6::kerosene::labels::kCallVehicle);
    bool named_the_cause = false;
    for (const std::string& message : no_data.kerosene.notifications) {
        if (message.find("vehicles.txt") != std::string::npos) named_the_cause = true;
    }
    CHECK(named_the_cause);
}

TEST(Row_TogglesDriveTheFeatures) {
    Rig rig;
    rig.kerosene.SetToggle("Restoration Enabled", true);
    rig.kerosene.SetToggle("Instant Car Theft", true);
    CHECK(rig.node().car_theft().instant_unlock());
    rig.kerosene.SetToggle("Restoration Enabled", false);
    CHECK(!rig.node().car_theft().instant_unlock());
}

TEST(Row_StatusShowsThePortCount) {
    Rig rig;
    const std::string text = rig.kerosene.TextOf("Status");
    CHECK(text.find("ports 6/8") != std::string::npos);
}

// ---- D. garage ledger  (C# 139-156, 164-169) -------------------------------

TEST(Garage_InsuranceFeeIsTenPercentFlooredAtFiveHundred) {
    CHECK_EQ(gta6::features::GarageLedger::InsuranceFeeFor(60000), 6000);
    CHECK_EQ(gta6::features::GarageLedger::InsuranceFeeFor(25000), 2500);
    CHECK_EQ(gta6::features::GarageLedger::InsuranceFeeFor(6500), 650);
    CHECK_EQ(gta6::features::GarageLedger::InsuranceFeeFor(1000000), 100000);
    CHECK_EQ(gta6::features::GarageLedger::InsuranceFeeFor(1000), 500);
    CHECK_EQ(gta6::features::GarageLedger::InsuranceFeeFor(-5), 500);
}

TEST(Garage_139_BuyRequiresAnOwnedGarage) {
    Rig rig;
    rig.economy.cash = 1000000;
    const auto result = rig.node().garage().TryBuyVehicle("sultan");
    CHECK_EQ(result.status, gta6::features::OpStatus::NoOwnedGarage);
    CHECK_EQ(rig.economy.cash, 1000000);
    CHECK_EQ(rig.node().garage().RecordCount(), 0);
}

TEST(Garage_139_BuyChargesAndUsesTheNextSlot) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK_EQ(rig.economy.cash, 970000);

    const auto result = rig.node().garage().TryBuyVehicle("sultan");
    CHECK(result.ok());
    CHECK_EQ(rig.economy.cash, 910000);
    CHECK_EQ(result.amount_charged, 60000);
    CHECK_EQ(rig.node().garage().RecordCount(), 1);
    CHECK_EQ(rig.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
}

TEST(Garage_140_GarageFullIsDistinctFromNoGarage) {
    Rig rig;
    rig.economy.cash = 5000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    for (int i = 0; i < 6; ++i) {
        CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    }
    const auto result = rig.node().garage().TryBuyVehicle("sultan");
    CHECK_EQ(result.status, gta6::features::OpStatus::GarageFull);
    CHECK_EQ(rig.node().garage().RecordCount(), 6);
}

TEST(Garage_BuyPersistFailureRefundsAndRollsBack) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    const int after_garage = rig.economy.cash;

    // Fail the ledger write only: the intent and wallet writes land, so the
    // refund path is the one under test.
    rig.world.persistence.fail_write_name = gta6::features::GarageLedger::kFileName;
    const auto result = rig.node().garage().TryBuyVehicle("sultan");
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK_EQ(rig.economy.cash, after_garage);
    CHECK_EQ(rig.node().garage().RecordCount(), 0);
}

TEST(Garage_141_CallSpawnsOnceThenRefusesASecond) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");

    const auto first = rig.node().garage().TryCallPersonalVehicle();
    CHECK(first.ok());
    CHECK_EQ(rig.world.vehicle.spawn_calls, 1);
    CHECK(rig.node().garage().HasActiveOut());

    const auto second = rig.node().garage().TryCallPersonalVehicle();
    CHECK_EQ(second.status, gta6::features::OpStatus::AlreadyOut);
    CHECK_EQ(rig.world.vehicle.spawn_calls, 1);
}

TEST(Garage_CallRefusesWithAReasonWhenTheBuildCannotSpawn) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");
    rig.world.vehicle.supports_spawn = false;

    const auto result = rig.node().garage().TryCallPersonalVehicle();
    CHECK_EQ(result.status, gta6::features::OpStatus::SpawnFailed);
    CHECK_EQ(rig.world.vehicle.spawn_calls, 0);
    // The message must name the real cause, not "move to a road". The table is
    // present here (Rig loads one), so the missing half is the spawn verb.
    CHECK(std::strstr(result.message, "cannot spawn vehicles") != nullptr);
}

TEST(Garage_CallSpawnFailureLeavesTheRecordStored) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");
    rig.world.vehicle.spawn_ok = false;

    const auto result = rig.node().garage().TryCallPersonalVehicle();
    CHECK_EQ(result.status, gta6::features::OpStatus::SpawnFailed);
    CHECK(!rig.node().garage().HasActiveOut());
    CHECK_EQ(rig.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
}

TEST(Garage_DeliveryRefusesWithoutTheModelTable) {
    // No key table: the failure is data, not the engine, and it must be said
    // that way — and no spawn may be attempted. The ledger is written by hand
    // because sales are disabled too when the table is missing.
    NoDataRig rig;
    rig.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "VEH=garage.port_gellhorn|0|sultan|Stored|Shared|0\n"
        "RECORD_COUNT=3\nEND_OF_FILE\n";
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Loaded);

    // Sales need the table as well, so nothing can be bought by accident.
    rig.economy.cash = 1000000;
    const auto sale = rig.node().garage().TryBuyVehicle("sultan");
    CHECK_EQ(sale.status, gta6::features::OpStatus::UnknownVehicleModel);
    CHECK(std::strstr(sale.message, "sales are disabled") != nullptr);

    const auto result = rig.node().garage().TryCallPersonalVehicle();
    CHECK_EQ(result.status, gta6::features::OpStatus::SpawnFailed);
    CHECK(std::strstr(result.message, "vehicles.txt") != nullptr);
    CHECK_EQ(rig.world.vehicle.spawn_calls, 0);
}

TEST(Garage_DeliveryRejectsASpawnedVehicleOfAnotherModel) {
    // The engine can hand back a different model. Booking it as "your car is
    // out" would lose the real one, so the delivery is cancelled and the entity
    // cleaned up.
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    rig.world.vehicle.alive = false;  // different model than requested

    const auto result = rig.node().garage().TryCallPersonalVehicle();
    CHECK_EQ(result.status, gta6::features::OpStatus::SpawnFailed);
    CHECK(std::strstr(result.message, "different vehicle") != nullptr);
    CHECK_EQ(rig.world.vehicle.delete_calls, 1);
    CHECK(!rig.node().garage().HasActiveOut());
    CHECK_EQ(rig.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
}

TEST(Garage_SaveMapsAKeyBackToTheCatalogueName) {
    // The engine reports a 0x key; the ledger stores the table's name, so the
    // data file is readable and a later delivery hashes the same string.
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());

    char key[32];
    std::snprintf(key, sizeof key, "0x%016llX",
                  static_cast<unsigned long long>(gta6::data::ModelKey("sultan")));
    rig.world.vehicle.in_vehicle = true;
    rig.world.vehicle.current_vehicle = 91;
    rig.world.vehicle.current_model = key;

    CHECK(rig.node().garage().TrySaveCurrentVehicleToGarage().ok());
    const gta6::features::Record* record = rig.node().garage().RecordAt(0);
    CHECK(record != nullptr);
    if (record != nullptr) CHECK_STR(record->model_id, "sultan");
}

TEST(Garage_SaveTakesTheBikeFlagFromTheTableNotTheEngine) {
    // The engine cannot answer "is this a bike"; the table can.
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());

    char key[32];
    std::snprintf(key, sizeof key, "0x%016llX",
                  static_cast<unsigned long long>(gta6::data::ModelKey("bati")));
    rig.world.vehicle.in_vehicle = true;
    rig.world.vehicle.current_vehicle = 92;
    rig.world.vehicle.current_model = key;
    rig.world.vehicle.current_is_bike = false;  // the engine's guess is wrong here

    CHECK(rig.node().garage().TrySaveCurrentVehicleToGarage().ok());
    const gta6::features::Record* record = rig.node().garage().RecordAt(0);
    CHECK(record != nullptr);
    if (record != nullptr) CHECK(record->is_bike);
}

TEST(Garage_144_StoreRequiresProximityThenReleasesTheEntity) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");
    rig.node().garage().TryCallPersonalVehicle();

    rig.world.vehicle.px = 5000.0f;
    rig.world.vehicle.py = 5000.0f;
    rig.world.vehicle.pz = 0.0f;
    const auto far = rig.node().garage().TryStoreActiveVehicle();
    CHECK_EQ(far.status, gta6::features::OpStatus::NotNearGarage);
    CHECK(rig.node().garage().HasActiveOut());

    rig.world.vehicle.px = 101.0f;
    rig.world.vehicle.py = -201.0f;
    rig.world.vehicle.pz = 30.0f;
    const auto near = rig.node().garage().TryStoreActiveVehicle();
    CHECK(near.ok());
    CHECK(!rig.node().garage().HasActiveOut());
    CHECK_EQ(rig.world.vehicle.delete_calls, 1);
    CHECK_EQ(rig.world.vehicle.mark_calls, 0);
}

TEST(Garage_145_StoreRefusedWhileThePlayerSitsInside) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");
    rig.node().garage().TryCallPersonalVehicle();

    rig.world.vehicle.player_vehicle = rig.node().garage().ActiveOutHandle();
    rig.world.vehicle.px = 100.0f;
    rig.world.vehicle.py = -200.0f;
    const auto result = rig.node().garage().TryStoreActiveVehicle();
    CHECK_EQ(result.status, gta6::features::OpStatus::PlayerInsideVehicle);
    CHECK(rig.node().garage().HasActiveOut());
}

TEST(Garage_147_DestructionOpensAClaimAndPayingItRestoresTheCar) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");
    rig.node().garage().TryCallPersonalVehicle();

    rig.world.vehicle.alive = false;
    rig.node().garage().SlowTick(1000);

    CHECK_EQ(rig.node().garage().DestroyedCount(), 1);
    CHECK(!rig.node().garage().HasActiveOut());
    CHECK_EQ(rig.node().garage().PendingClaimFee(), 6000);
    CHECK_EQ(rig.world.vehicle.mark_calls, 0);
    CHECK_EQ(rig.world.vehicle.release_slot_calls, 1);

    const int before = rig.economy.cash;
    const auto claim = rig.node().garage().TryPayInsuranceClaim();
    CHECK(claim.ok());
    CHECK_EQ(claim.amount_charged, 6000);
    CHECK_EQ(rig.economy.cash, before - 6000);
    CHECK_EQ(rig.node().garage().DestroyedCount(), 0);
    CHECK_EQ(rig.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);

    CHECK_EQ(rig.node().garage().TryPayInsuranceClaim().status,
             gta6::features::OpStatus::VehicleNotDestroyed);
}

TEST(Garage_148_ClaimWithInsufficientFundsChangesNothing) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");
    rig.node().garage().TryCallPersonalVehicle();
    rig.world.vehicle.alive = false;
    rig.node().garage().SlowTick(1000);

    rig.economy.cash = 100;
    const auto claim = rig.node().garage().TryPayInsuranceClaim();
    CHECK_EQ(claim.status, gta6::features::OpStatus::InsufficientFunds);
    CHECK_EQ(rig.economy.cash, 100);
    CHECK_EQ(rig.node().garage().DestroyedCount(), 1);
}

// ---- locations and properties ----------------------------------------------
// Probes, run 2026-12-14, each diff-verified before the red was trusted:
//   (a) id whitespace loop scans the name instead          -> Leonida_RejectsMalformedRows
//   (b) the garage_count_==0 refusal is removed            -> Garage_RefusesWithAReasonWhenLocationDataIsMissing
//   (c) page labels/options move back to file statics      -> Page_LabelsAndOptionsBelongToTheirInstance
//   (d) proximity always applies the vertical distance     -> Proximity_UsesHeightOnlyWhenTheDataMeasuredIt
//   (e) one CSV x drifts from the upstream pin             -> Leonida_LoadsTheBundledCsv + Leonida_PinnedRowsMatchTheUpstreamFile
//   (f) Wiring stops installing the table                  -> Wiring_InstallsTheLocationTable + 3 more

constexpr const char* kCsvHeader = "id,source_id,name,x,y,z_source,radius_m,slots,price\n";

TEST(Leonida_LoadsTheBundledCsv) {
    gta6::data::LeonidaData data;
    const std::string path = std::string(GTAVI_SOURCE_DIR) + "\\data\\leonida\\locations.csv";
    CHECK_EQ(data.LoadFile(path.c_str()), 3);
    CHECK(data.valid());
    if (!data.valid()) return;

    const auto* banner = data.Find("garage.port_gellhorn");
    CHECK(banner != nullptr);
    if (banner != nullptr) {
        CHECK_STR(banner->source_id, "L2423");
        CHECK_STR(banner->name, "Banner Parking Garage");
        CHECK(std::fabs(banner->x - -1680.1f) < 0.05f);
        CHECK(std::fabs(banner->y - -695.5f) < 0.05f);
        CHECK(!banner->height_known);
        CHECK_EQ(banner->slots, 6);
        CHECK_EQ(banner->price, 30000);
        CHECK_EQ(banner->radius, 40.0f);
    }

    const auto* estate = data.Find("safehouse.leonida_keys");
    CHECK(estate != nullptr);
    if (estate != nullptr) {
        CHECK_STR(estate->source_id, "L2731");
        CHECK_STR(estate->name, "Vercetti Estate");
        CHECK(std::fabs(estate->x - 906.3f) < 0.05f);
        CHECK(std::fabs(estate->y - 661.1f) < 0.05f);
        CHECK_EQ(estate->price, 150000);
    }

    const auto* paradise = data.Find("garage.grassrivers");
    CHECK(paradise != nullptr);
    if (paradise != nullptr) {
        CHECK_STR(paradise->source_id, "L1495");
        CHECK_STR(paradise->name, "Paradise Garage");
        CHECK(std::fabs(paradise->x - -4088.0f) < 0.05f);
        CHECK(std::fabs(paradise->y - -2424.2f) < 0.05f);
        CHECK_EQ(paradise->price, 34900);
    }
}

TEST(Leonida_AcceptsBomAndCrlf) {
    const std::string text =
        std::string("\xEF\xBB\xBF") +
        "id,source_id,name,x,y,z_source,radius_m,slots,price\r\n"
        "garage.port_gellhorn,T1,Banner Parking Garage,100,-200,ground,40,6,30000\r\n"
        "garage.grassrivers,T3,Paradise Garage,400,900,25,40,4,34900\r\n";

    gta6::data::LeonidaData data;
    CHECK_EQ(data.LoadText(text.c_str()), 2);
    CHECK(data.valid());
    const auto* banner = data.Find("garage.port_gellhorn");
    CHECK(banner != nullptr);
    if (banner != nullptr) CHECK(!banner->height_known);
}

TEST(Leonida_RejectsMalformedRows) {
    struct Case {
        const char* row;
        const char* needle;
    };
    const Case cases[] = {
        {"garage.bad,T1,X,0,0,ground,40,4", "nine fields"},
        {"garage.bad,T1,X,nan,0,ground,40,4,30000", "finite"},
        {"garage.bad,T1,X,0,0,high,40,4,30000", "z_source"},
        {"garage.bad,T1,X,0,0,ground,0,4,30000", "radius"},
        {"garage.bad,T1,X,0,0,ground,40,0,30000", "slots"},
        {"garage.bad,T1,X,0,0,ground,40,4,0", "price"},
        {"garage.bad,T1,X,0,0,ground,40,21,1", "slots"},
        {" garage.bad,T1,X,0,0,ground,40,4,30000", "whitespace"},
        {"garage.bad,T1, X,0,0,ground,40,4,30000", "whitespace"},
    };
    for (const Case& c : cases) {
        const std::string text = std::string(kCsvHeader) + c.row + "\n";
        gta6::data::LeonidaData data;
        CHECK_EQ(data.LoadText(text.c_str()), 0);
        CHECK(!data.valid());
        CHECK(std::strstr(data.Error(), c.needle) != nullptr);
    }

    // A wrong header is rejected before any row is looked at.
    gta6::data::LeonidaData header;
    CHECK_EQ(header.LoadText("id,source,name,x,y,z,radius,slots,price\n"), 0);
    CHECK(std::strstr(header.Error(), "header") != nullptr);

    // Duplicate ids and duplicate source rows are both ambiguous on load.
    gta6::data::LeonidaData duplicate;
    const std::string twice = std::string(kCsvHeader) +
                              "garage.a,T1,A,0,0,ground,40,4,1\n"
                              "garage.a,T2,B,1,1,ground,40,4,1\n";
    CHECK_EQ(duplicate.LoadText(twice.c_str()), 0);
    CHECK(std::strstr(duplicate.Error(), "duplicate id") != nullptr);

    gta6::data::LeonidaData duplicate_source;
    const std::string same_source = std::string(kCsvHeader) +
                                    "garage.a,T1,A,0,0,ground,40,4,1\n"
                                    "garage.b,T1,B,1,1,ground,40,4,1\n";
    CHECK_EQ(duplicate_source.LoadText(same_source.c_str()), 0);
    CHECK(std::strstr(duplicate_source.Error(), "duplicate source_id") != nullptr);

    // Nine rows is more than the ledger can hold.
    std::string many = kCsvHeader;
    for (int i = 0; i < 9; ++i) {
        char row[120];
        std::snprintf(row, sizeof row, "garage.g%d,T%d,G,%d,0,ground,40,4,1\n", i, i, i);
        many += row;
    }
    gta6::data::LeonidaData overflow;
    CHECK_EQ(overflow.LoadText(many.c_str()), 0);
    CHECK(std::strstr(overflow.Error(), "more rows") != nullptr);
}

TEST(Leonida_PinnedRowsMatchTheUpstreamFile) {
    const std::string pin_path =
        std::string(GTAVI_SOURCE_DIR) + "\\tests\\data\\upstream_locations_pin.txt";
    const std::string pins = ReadWholeFile(pin_path);
    CHECK(!pins.empty());

    gta6::data::LeonidaData data;
    const std::string csv = std::string(GTAVI_SOURCE_DIR) + "\\data\\leonida\\locations.csv";
    CHECK_EQ(data.LoadFile(csv.c_str()), 3);
    if (!data.valid()) return;

    // Two routes, one answer: the CSV row and the pinned upstream row must
    // agree on id, coordinates and name. A drift here means the credit line
    // points at data the mod no longer uses.
    std::size_t cursor = 0;
    int checked = 0;
    while (cursor < pins.size()) {
        const std::size_t end = pins.find('\n', cursor);
        const std::string line = pins.substr(cursor, end == std::string::npos ? std::string::npos
                                                                             : end - cursor);
        cursor = end == std::string::npos ? pins.size() : end + 1;
        if (line.empty() || line[0] == '#') continue;

        char source[16] = {};
        char name[64] = {};
        float x = 0.0f;
        float y = 0.0f;
        CHECK(std::sscanf(line.c_str(), "%15[^|]|%f|%f|%63[^\n]", source, &x, &y, name) == 4);
        const gta6::data::LocationRow* row = data.FindBySource(source);
        CHECK(row != nullptr);
        if (row != nullptr) {
            CHECK(std::fabs(row->x - x) < 0.05f);
            CHECK(std::fabs(row->y - y) < 0.05f);
            CHECK_STR(row->name, name);
        }
        ++checked;
    }
    CHECK_EQ(checked, 3);

    // The live comparison is opt-in because CI has no game install. Set the
    // variable to run the same three rows against Kerosene's real file.
    const char* live = std::getenv("GTAVI_KEROSENE_LOCATIONS");
    if (live != nullptr) {
        const std::string upstream = ReadWholeFile(live);
        CHECK(!upstream.empty());
        struct CaseRow {
            const char* source;
            float x;
            float y;
            const char* name;
        };
        const CaseRow rows[] = {
            {"L2423", -1680.1f, -695.5f, "Banner Parking Garage"},
            {"L2731", 906.3f, 661.1f, "Vercetti Estate"},
            {"L1495", -4088.0f, -2424.2f, "Paradise Garage"},
        };
        for (const CaseRow& expected : rows) {
            char prefix[64];
            std::snprintf(prefix, sizeof prefix, "%s|%.1f|%.1f|", expected.source, expected.x,
                          expected.y);
            CHECK(upstream.find(prefix) != std::string::npos);
            CHECK(upstream.find(expected.name) != std::string::npos);
        }
    }
}

TEST(Proximity_UsesTheFortyMetreHorizontalBand) {
    auto store_at = [](float offset) -> bool {
        Rig rig;
        rig.economy.cash = 1000000;
        CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
        CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
        CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
        rig.world.vehicle.px = 100.0f + offset;
        rig.world.vehicle.py = -200.0f;
        rig.world.vehicle.pz = 30.0f;
        return rig.node().garage().TryStoreActiveVehicle().ok();
    };
    CHECK(store_at(39.9f));
    CHECK(store_at(40.0f));
    CHECK(!store_at(40.1f));
}

TEST(Proximity_UsesHeightOnlyWhenTheDataMeasuredIt) {
    // Ground data: a car 50 m above the marker is still inside the band,
    // because the source's z=0 is not a height.
    {
        fake::FakeKerosene kerosene;
        fake::World world;
        Economy economy;
        economy.cash = 1000000;
        world.services.economy = &economy;
        world.services.capabilities.economy = true;
        world.leonida.LoadText(
            "id,source_id,name,x,y,z_source,radius_m,slots,price\n"
            "garage.port_gellhorn,T1,Banner,100,-200,ground,40,6,30000\n");
        gta6::addon::Instance instance;
        CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));
        CHECK(instance.restoration()->garage().TryBuyGarage("garage.port_gellhorn").ok());
        CHECK(instance.restoration()->garage().TryBuyVehicle("sultan").ok());
        CHECK(instance.restoration()->garage().TryCallPersonalVehicle().ok());
        world.vehicle.px = 100.0f;
        world.vehicle.py = -200.0f;
        world.vehicle.pz = 50.0f;
        CHECK(instance.restoration()->garage().TryStoreActiveVehicle().ok());
    }

    // Measured height: 50 m above the marker is outside the sphere.
    {
        Rig rig;
        rig.economy.cash = 1000000;
        CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
        CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
        CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
        rig.world.vehicle.px = 100.0f;
        rig.world.vehicle.py = -200.0f;
        rig.world.vehicle.pz = 80.0f;  // marker is 30
        CHECK(!rig.node().garage().TryStoreActiveVehicle().ok());
    }
}

TEST(Page_BuyRowsComeFromTheDataAndPressBuys) {
    Rig rig;
    rig.economy.cash = 1000000;

    // Three properties, one row each, label built from the row it charges for.
    CHECK(rig.kerosene.Find("Buy Port Gellhorn Garage ($30,000)") != nullptr);
    CHECK(rig.kerosene.Find("Buy Leonida Keys Safehouse ($150,000)") != nullptr);
    CHECK(rig.kerosene.Find("Buy Grassrivers Garage ($34,900)") != nullptr);

    rig.kerosene.Press("Buy Port Gellhorn Garage ($30,000)");
    CHECK(rig.node().garage().IsGarageOwned("garage.port_gellhorn"));
    CHECK_EQ(rig.economy.cash, 970000);
}

TEST(Page_LabelsAndOptionsBelongToTheirInstance) {
    // Two live instances with different prices and different first models. With
    // file-static label or option arrays the second Build overwrites the first,
    // and the first page then reads the second's text.
    fake::FakeKerosene first_api;
    fake::World first_world;
    Economy first_economy;
    first_economy.cash = 1000000;
    first_world.services.economy = &first_economy;
    first_world.services.capabilities.economy = true;
    first_world.leonida.LoadText(
        "id,source_id,name,x,y,z_source,radius_m,slots,price\n"
        "garage.port_gellhorn,T1,Banner Parking Garage,100,-200,30,40,6,30000\n");
    first_world.catalogue.LoadText(
        "model,name,category,price\n"
        "alpha,Alpha,Sports,1000\n");
    first_world.catalog.Clear();
    first_world.catalog.LoadText("Sports|alpha\n");
    gta6::addon::Instance first;
    CHECK_EQ(first.Init(&first_api.api, first_world.services), static_cast<int32_t>(KEROSENE_OK));

    fake::FakeKerosene second_api;
    fake::World second_world;
    Economy second_economy;
    second_economy.cash = 1000000;
    second_world.services.economy = &second_economy;
    second_world.services.capabilities.economy = true;
    second_world.leonida.LoadText(
        "id,source_id,name,x,y,z_source,radius_m,slots,price\n"
        "garage.port_gellhorn,T1,Banner Parking Garage,100,-200,30,40,6,99999\n");
    second_world.catalogue.LoadText(
        "model,name,category,price\n"
        "beta,Beta,Sports,2000\n");
    second_world.catalog.Clear();
    second_world.catalog.LoadText("Sports|beta\n");
    gta6::addon::Instance second;
    CHECK_EQ(second.Init(&second_api.api, second_world.services), static_cast<int32_t>(KEROSENE_OK));

    const fake::ItemRecord* first_button =
        first_api.Find("Buy Banner Parking Garage ($30,000)");
    CHECK(first_button != nullptr);
    if (first_button != nullptr) {
        CHECK(first_button->raw_label != nullptr);
        if (first_button->raw_label != nullptr) {
            CHECK_STR(first_button->raw_label, "Buy Banner Parking Garage ($30,000)");
        }
    }

    const fake::ItemRecord* first_list = first_api.Find(gta6::kerosene::labels::kBuyVehicle);
    CHECK(first_list != nullptr);
    if (first_list != nullptr && first_list->raw_options != nullptr) {
        CHECK(first_list->raw_option_count >= 1);
        CHECK_STR(first_list->raw_options[0], "Alpha ($1,000)");
    }

    const fake::ItemRecord* second_list = second_api.Find(gta6::kerosene::labels::kBuyVehicle);
    CHECK(second_list != nullptr);
    if (second_list != nullptr && second_list->raw_options != nullptr) {
        CHECK(second_list->raw_option_count >= 1);
        CHECK_STR(second_list->raw_options[0], "Beta ($2,000)");
    }
}

TEST(Garage_RefusesWithAReasonWhenLocationDataIsMissing) {
    fake::FakeKerosene kerosene;
    fake::World world;
    Economy economy;
    economy.cash = 1000000;
    world.services.economy = &economy;
    world.services.capabilities.economy = true;
    world.leonida.Clear("locations.csv missing");

    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));
    gta6::features::Restoration& node = *instance.restoration();

    CHECK_EQ(node.garage().GarageCount(), 0);
    CHECK_STR(node.DataError(), "locations.csv missing");
    CHECK_EQ(node.garage().TryBuyGarage("garage.port_gellhorn").status,
             gta6::features::OpStatus::LocationDataMissing);
    CHECK_EQ(node.garage().TryBuyVehicle("sultan").status,
             gta6::features::OpStatus::LocationDataMissing);

    const std::string status = kerosene.TextOf(gta6::kerosene::labels::kGarageStatus);
    CHECK(status.find("unavailable: locations.csv missing") != std::string::npos);
}

TEST(Wiring_InstallsTheLocationTable) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("wiring_leonida");
    const std::string dir = PrepareDataDir(root);

    fake::FakeKerosene kerosene;
    kerosene.data_dir = dir;
    fake::World world;
    world.services.economy = nullptr;
    world.services.persistence = nullptr;
    world.services.catalog = nullptr;
    world.services.leonida = nullptr;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services built = wiring.Build(&kerosene.api, world.services);
    CHECK(built.leonida == &wiring.leonida());
    CHECK(wiring.leonida().valid());
    CHECK_EQ(wiring.leonida().Count(), 3);
    CHECK(built.catalogue == &wiring.catalogue());
    CHECK(wiring.catalogue().valid());
    CHECK_EQ(wiring.catalogue().Count(), 4);

    // Refusal still installs the object, invalid: production must never see a
    // null pointer that could be mistaken for "use the old placeholders".
    kerosene.fail_get_data_dir = true;
    const gta6::ports::Services refused = wiring.Build(&kerosene.api, built);
    CHECK(refused.leonida == &wiring.leonida());
    CHECK(!wiring.leonida().valid());
    CHECK(wiring.leonida().Error()[0] != '\0');
    CHECK(refused.catalogue == &wiring.catalogue());
    CHECK(!wiring.catalogue().valid());

    std::error_code ec;
    fs::remove_all(root, ec);
}

// ---- priced catalogue ------------------------------------------------------
// Probes, run 2026-12-14, each diff-verified then restored:
//   (a) spawn-side ModelKnown gate removed      -> Delivery_UnknownModelInTheLedgerRefusesBeforeSpawn
//   (b) sales skip the model-table requirement  -> Garage_DeliveryRefusesWithoutTheModelTable
//   (c) any category string accepted            -> Catalogue_SkipsABadRowWithAReason + NoValidRows
//   (d) list label drops the price              -> Page_ShowsThePriceBeforeSelection + LabelsBelong
//   (e) CSV sells a model the pin lacks         -> Catalogue_LoadsTheBundledCsv + PinnedModelsExist
//   (f) Wiring stops installing the catalogue   -> Wiring_InstallsTheLocationTable + 2 restore tests

TEST(Catalogue_LoadsTheBundledCsv) {
    gta6::data::VehicleCatalogue catalogue;
    const std::string path = std::string(GTAVI_SOURCE_DIR) + "\\data\\leonida\\catalogue.csv";
    CHECK_EQ(catalogue.LoadFile(path.c_str()), 12);
    CHECK(catalogue.valid());
    CHECK_EQ(catalogue.Skipped(), 0);

    const auto* futo = catalogue.Find("futo");
    CHECK(futo != nullptr);
    if (futo != nullptr) {
        CHECK_STR(futo->name, "Futo");
        CHECK_STR(futo->category, "Classic");
        CHECK_EQ(futo->price, 9000);  // the acceptance run buys this price
    }
    const auto* sanchez = catalogue.Find("sanchez");
    CHECK(sanchez != nullptr);
    if (sanchez != nullptr) CHECK_STR(sanchez->category, "Motorcycle");
}

TEST(Catalogue_SkipsABadRowWithAReason) {
    const std::string text =
        "model,name,category,price\n"
        "futo,Futo,Classic,9000\n"
        "broken,Broken,Spaceship,1\n"
        "sultan,Sultan,Sports,0\n";
    gta6::data::VehicleCatalogue catalogue;
    CHECK_EQ(catalogue.LoadText(text.c_str()), 1);
    CHECK(catalogue.valid());
    CHECK_EQ(catalogue.Skipped(), 2);
    // The first skip is named, with its line, so a typo is not silent.
    CHECK(std::strstr(catalogue.Error(), "category") != nullptr);
    CHECK(catalogue.Find("broken") == nullptr);
}

TEST(Catalogue_NoValidRowsDisablesSales) {
    fake::FakeKerosene kerosene;
    fake::World world;
    world.catalogue.LoadText("model,name,category,price\nbroken,Broken,Spaceship,1\n");
    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));

    gta6::features::Restoration& node = *instance.restoration();
    CHECK_EQ(node.garage().ListingCount(), 0);
    CHECK(node.CatalogueError()[0] != '\0');
    CHECK(kerosene.Find(gta6::kerosene::labels::kBuyVehicle) == nullptr);
    CHECK_EQ(node.garage().TryBuyVehicle("sultan").status,
             gta6::features::OpStatus::UnknownVehicleModel);
}

TEST(Catalogue_PinnedModelsExistInTheUpstreamFile) {
    const std::string pin_path =
        std::string(GTAVI_SOURCE_DIR) + "\\tests\\data\\upstream_models_pin.txt";
    const std::string pins = ReadWholeFile(pin_path);
    CHECK(!pins.empty());

    gta6::data::VehicleCatalogue catalogue;
    const std::string csv = std::string(GTAVI_SOURCE_DIR) + "\\data\\leonida\\catalogue.csv";
    CHECK_EQ(catalogue.LoadFile(csv.c_str()), 12);
    if (!catalogue.valid()) return;

    std::vector<std::string> models;
    std::size_t cursor = 0;
    while (cursor < pins.size()) {
        const std::size_t end = pins.find('\n', cursor);
        std::string line = pins.substr(cursor, end == std::string::npos ? std::string::npos
                                                                       : end - cursor);
        cursor = end == std::string::npos ? pins.size() : end + 1;
        if (line.empty() || line[0] == '#') continue;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        models.push_back(line);
        CHECK(catalogue.Find(line.c_str()) != nullptr);
    }
    CHECK_EQ(models.size(), static_cast<std::size_t>(12));

    // Opt-in live half: every pinned model must be a line in Kerosene's own
    // vehicles.txt (category|model), so the shop cannot sell a name the game
    // does not key.
    const char* live = std::getenv("GTAVI_KEROSENE_VEHICLES");
    if (live != nullptr) {
        const std::string upstream = ReadWholeFile(live);
        CHECK(!upstream.empty());
        for (const std::string& model : models) {
            const std::string needle = "|" + model;
            bool found = false;
            std::size_t pos = 0;
            while (!found && (pos = upstream.find(needle, pos)) != std::string::npos) {
                const std::size_t after = pos + needle.size();
                found = after >= upstream.size() || upstream[after] == '\n' ||
                        upstream[after] == '\r' || upstream[after] == '|';
                ++pos;
            }
            CHECK(found);
        }
    }
}

TEST(Delivery_UnknownModelInTheLedgerRefusesBeforeSpawn) {
    Rig rig;
    rig.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "VEH=garage.port_gellhorn|0|totallyfake|Stored|Shared|0\n"
        "RECORD_COUNT=3\nEND_OF_FILE\n";
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Loaded);

    const auto result = rig.node().garage().TryCallPersonalVehicle();
    CHECK_EQ(result.status, gta6::features::OpStatus::SpawnFailed);
    CHECK(std::strstr(result.message, "not in the game's vehicle table") != nullptr);
    CHECK_EQ(rig.world.vehicle.spawn_calls, 0);
}

TEST(Page_ShowsThePriceBeforeSelection) {
    Rig rig;
    const fake::ItemRecord* list = rig.kerosene.Find(gta6::kerosene::labels::kBuyVehicle);
    CHECK(list != nullptr);
    if (list != nullptr && list->raw_options != nullptr) {
        CHECK(list->raw_option_count >= 1);
        if (list->raw_option_count >= 1) CHECK_STR(list->raw_options[0], "Cheetah ($650,000)");
    }
}

TEST(Page_ListsEveryBundledCatalogueRow) {
    fake::FakeKerosene kerosene;
    fake::World world;
    const std::string csv = std::string(GTAVI_SOURCE_DIR) + "\\data\\leonida\\catalogue.csv";
    CHECK_EQ(world.catalogue.LoadFile(csv.c_str()), 12);
    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));

    CHECK_EQ(instance.restoration()->garage().ListingCount(), 12);
    const fake::ItemRecord* list = kerosene.Find(gta6::kerosene::labels::kBuyVehicle);
    CHECK(list != nullptr);
    if (list != nullptr) CHECK_EQ(list->raw_option_count, static_cast<uint32_t>(12));
}

// ---- road delivery and clock -----------------------------------------------
// Probes, run 2026-12-14, each diff-verified then restored:
//   (a) adapter reads the player heading again -> Adapter_SpawnUsesTheRoadHeadingNotThePlayers
//   (b) ledger zeroes the node heading         -> RoadSpawn_CarriesTheNodeHeadingIntoTheSpawnCall
//   (c) max distance unenforced                -> RoadProbe_AcceptsOnlyTheTenToFortyMetreBand
//   (d) non-finite outputs accepted            -> RoadProbe_AcceptsOnlyTheTenToFortyMetreBand
//   (e) clock accepts a non-finite hour        -> Clock_ToClockMinutesWrapsAndFloors
//   (f) clock row never reaches the service    -> Page_ClockRowsCallTheWorldService

TEST(RoadProbe_AcceptsOnlyTheTenToFortyMetreBand) {
    auto accepted = [](float offset) -> bool {
        gta6::ports::RoadSpawn spawn;
        spawn.x = offset;
        spawn.y = 0.0f;
        spawn.z = 0.0f;
        spawn.heading = 90.0f;
        const char* reason = nullptr;
        return gta6::game::AcceptRoadSpawn(0.0f, 0.0f, spawn, 10.0f, 40.0f, &reason);
    };
    CHECK(!accepted(9.99f));
    CHECK(accepted(10.0f));
    CHECK(accepted(40.0f));
    CHECK(!accepted(40.01f));

    // A native can return true with garbage in the buffers. Refuse those before
    // a car is created on them.
    gta6::ports::RoadSpawn bad;
    bad.x = std::numeric_limits<float>::quiet_NaN();
    bad.y = 20.0f;
    bad.heading = 90.0f;
    const char* reason = nullptr;
    CHECK(!gta6::game::AcceptRoadSpawn(0.0f, 0.0f, bad, 10.0f, 40.0f, &reason));
    CHECK(reason != nullptr);

    gta6::ports::RoadSpawn bad_heading;
    bad_heading.x = 20.0f;
    bad_heading.heading = std::numeric_limits<float>::infinity();
    CHECK(!gta6::game::AcceptRoadSpawn(0.0f, 0.0f, bad_heading, 10.0f, 40.0f, &reason));
}

TEST(RoadSpawn_NormalizesDegreesButNotRadians) {
    // spawnVehicle takes radians. A radian-shaped value must pass through
    // untouched; a degree-shaped one is converted. The old branch converted the
    // radian case, which sent ~0.05 rad for a 3.14 rad node.
    CHECK_EQ(gta6::game::NormalizeHeadingToRadians(0.0f), 0.0f);
    CHECK_EQ(gta6::game::NormalizeHeadingToRadians(3.14f), 3.14f);
    CHECK_EQ(gta6::game::NormalizeHeadingToRadians(6.2f), 6.2f);
    CHECK(gta6::game::NormalizeHeadingToRadians(180.0f) > 3.1414f);
    CHECK(gta6::game::NormalizeHeadingToRadians(180.0f) < 3.1418f);
    CHECK(gta6::game::NormalizeHeadingToRadians(359.9f) > 6.2799f);
    CHECK(gta6::game::NormalizeHeadingToRadians(359.9f) < 6.2827f);
    CHECK(gta6::game::NormalizeHeadingToRadians(-90.0f) > -1.5713f);
    CHECK(gta6::game::NormalizeHeadingToRadians(-90.0f) < -1.5703f);
    // Boundary and non-finite: 6.3 stays radians, 6.31 converts, NaN passes
    // through unchanged for AcceptRoadSpawn to refuse by name.
    CHECK_EQ(gta6::game::NormalizeHeadingToRadians(6.3f), 6.3f);
    CHECK(gta6::game::NormalizeHeadingToRadians(6.31f) > 0.1100f);
    CHECK(gta6::game::NormalizeHeadingToRadians(6.31f) < 0.1103f);
    CHECK(std::isnan(gta6::game::NormalizeHeadingToRadians(std::nanf(""))));
}

TEST(RoadSpawn_CarriesTheNodeHeadingIntoTheSpawnCall) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());

    rig.world.vehicle.px = 120.0f;
    rig.world.vehicle.py = -190.0f;
    rig.world.vehicle.pz = 30.0f;
    rig.world.vehicle.road_heading = 110.0f;
    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());

    CHECK_EQ(rig.world.vehicle.road_calls, 1);
    CHECK_EQ(rig.world.vehicle.spawn_calls, 1);
    CHECK_EQ(rig.world.vehicle.last_spawn.heading, 110.0f);
    CHECK_EQ(rig.world.vehicle.last_spawn.x, 120.0f);
    CHECK_EQ(rig.world.vehicle.last_spawn.y, -190.0f);
    CHECK_EQ(rig.world.vehicle.last_spawn.z, 30.0f);
}

TEST(RoadSpawn_RefusalLeavesWalletAndRecordUntouched) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    const int cash_before = rig.economy.cash;

    rig.world.vehicle.road_ok = false;
    const auto refused = rig.node().garage().TryCallPersonalVehicle();
    CHECK_EQ(refused.status, gta6::features::OpStatus::SpawnFailed);
    CHECK(std::strstr(refused.message, "No clear road") != nullptr);
    CHECK_EQ(rig.world.vehicle.spawn_calls, 0);
    CHECK_EQ(rig.economy.cash, cash_before);
    CHECK(!rig.node().garage().HasActiveOut());
    const auto* record = rig.node().garage().RecordAt(0);
    CHECK(record != nullptr);
    if (record != nullptr) CHECK_EQ(record->state, gta6::features::VehicleState::Stored);

    rig.world.vehicle.road_ok = true;
    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
    CHECK_EQ(rig.world.vehicle.spawn_calls, 1);
}

TEST(Adapter_SpawnUsesTheRoadHeadingNotThePlayers) {
    // The adapter cannot run headlessly. This is the source-level guard that the
    // player-heading re-read has not crept back into the spawn function, and it
    // refuses loudly if the function boundaries move.
    const std::string path =
        std::string(GTAVI_SOURCE_DIR) + "\\src\\game\\vicehook_game.cpp";
    const std::string src = ReadWholeFile(path);
    CHECK(!src.empty());
    const std::size_t start = src.find("bool SpawnPersonalVehicle(");
    const std::size_t end = src.find("bool TryGetCurrentPlayerVehicleInfo(", start);
    CHECK(start != std::string::npos);
    CHECK(end != std::string::npos);
    if (start == std::string::npos || end == std::string::npos) return;

    const std::string body = src.substr(start, end - start);
    CHECK(body.find("GET_ENTITY_HEADING") == std::string::npos);
    CHECK(body.find("spawn.heading") != std::string::npos);
    // The unit conversion lives in one pinned helper; an inline `*= 0.0174533f`
    // in the wrong branch is exactly the defect this guards.
    CHECK(src.find("NormalizeHeadingToRadians(hdg[0])") != std::string::npos);
}

TEST(Adapter_TargetLookupsDoNotLeakHandleSlots) {
    // The eight-slot table leaked one slot per distinct car the player entered,
    // so car theft killed delivery after a few cars. The read paths must go
    // through Track (find, or allocate one and release the previous owned one),
    // never a bare ToId.
    const std::string path =
        std::string(GTAVI_SOURCE_DIR) + "\\src\\game\\vicehook_game.cpp";
    const std::string src = ReadWholeFile(path);
    CHECK(!src.empty());

    const std::size_t target = src.find("int GetTargetVehicleHandle() override {");
    const std::size_t locked = src.find("bool IsVehicleLocked(", target);
    CHECK(target != std::string::npos);
    CHECK(locked != std::string::npos);
    if (target == std::string::npos || locked == std::string::npos) return;
    const std::string target_body = src.substr(target, locked - target);
    CHECK(target_body.find("Track(") != std::string::npos);
    CHECK(target_body.find("ToId(") == std::string::npos);

    const std::size_t player = src.find("int PlayerVehicle() override {");
    const std::size_t occupying = src.find("bool IsPlayerOccupyingVehicle(", player);
    CHECK(player != std::string::npos);
    CHECK(occupying != std::string::npos);
    if (player == std::string::npos || occupying == std::string::npos) return;
    const std::string player_body = src.substr(player, occupying - player);
    CHECK(player_body.find("Track(") != std::string::npos);
    CHECK(player_body.find("ToId(") == std::string::npos);

    // The spawned car belongs to the garage and must be allocated with ToId.
    // Switching this line to Track makes it target-owned; the next car the
    // player enters then releases it, and the reconciliation tick books the
    // delivered car Destroyed.
    const std::size_t spawn = src.find("bool SpawnPersonalVehicle(");
    const std::size_t info = src.find("bool TryGetCurrentPlayerVehicleInfo(", spawn);
    CHECK(spawn != std::string::npos);
    CHECK(info != std::string::npos);
    if (spawn == std::string::npos || info == std::string::npos) return;
    const std::string spawn_body = src.substr(spawn, info - spawn);
    CHECK(spawn_body.find("ToId(vehicle)") != std::string::npos);
    CHECK(spawn_body.find("Track(vehicle)") == std::string::npos);
}

TEST(Wiring_TheExportedShellCallsBuildThenInit) {
    // CMakeLists claims a test reads src/addon.cpp; before this one, no test did,
    // so the call that makes the addon live could be deleted with a green suite.
    const std::string path = std::string(GTAVI_SOURCE_DIR) + "\\src\\addon.cpp";
    const std::string src = ReadWholeFile(path);
    CHECK(!src.empty());
    const std::size_t init = src.find("kerosene_addon_init(");
    const std::size_t shutdown = src.find("kerosene_addon_shutdown(", init);
    CHECK(init != std::string::npos);
    CHECK(shutdown != std::string::npos);
    if (init == std::string::npos || shutdown == std::string::npos) return;

    const std::string init_body = src.substr(init, shutdown - init);
    // Presence is not enough: Build must see the real services, and Init must
    // see what Build returned. Swap two lines and the addon still compiles.
    const std::size_t services_at = init_body.find("InstallViceHookServices()");
    const std::size_t build_at = init_body.find("g_wiring.Build(api, services)");
    const std::size_t catalog_at = init_body.find("SetModelCatalog(built.catalog)");
    const std::size_t init_at = init_body.find("Get().Init(api, built)");
    CHECK(services_at != std::string::npos);
    CHECK(build_at != std::string::npos);
    CHECK(catalog_at != std::string::npos);
    CHECK(init_at != std::string::npos);
    if (services_at == std::string::npos || build_at == std::string::npos ||
        catalog_at == std::string::npos || init_at == std::string::npos) {
        return;
    }
    CHECK(services_at < build_at);
    CHECK(build_at < catalog_at);
    CHECK(catalog_at < init_at);

    // Bounded to the shutdown function, not "anything later in the file".
    const std::size_t close = src.find('}', shutdown);
    CHECK(close != std::string::npos);
    if (close == std::string::npos) return;
    const std::string shutdown_body = src.substr(shutdown, close - shutdown);
    CHECK(shutdown_body.find("Get().Shutdown()") != std::string::npos);
}

TEST(Clock_ToClockMinutesWrapsAndFloors) {
    int minutes = -1;
    CHECK(gta6::features::ToClockMinutes(0.0, &minutes));
    CHECK_EQ(minutes, 0);
    CHECK(gta6::features::ToClockMinutes(5.5, &minutes));
    CHECK_EQ(minutes, 330);
    CHECK(gta6::features::ToClockMinutes(23.99, &minutes));
    CHECK_EQ(minutes, 1439);
    CHECK(gta6::features::ToClockMinutes(-0.5, &minutes));
    CHECK_EQ(minutes, 1410);
    CHECK(gta6::features::ToClockMinutes(25.0, &minutes));
    CHECK_EQ(minutes, 60);

    CHECK(!gta6::features::ToClockMinutes(std::numeric_limits<double>::quiet_NaN(), &minutes));
    CHECK(!gta6::features::ToClockMinutes(std::numeric_limits<double>::infinity(), &minutes));
    CHECK(!gta6::features::ToClockMinutes(12.0, nullptr));
}

TEST(Page_ClockRowsCallTheWorldService) {
    fake::FakeKerosene kerosene;
    fake::World world;
    fake::WorldService clock;
    Economy economy;
    world.services.economy = &economy;
    world.services.world = &clock;
    world.services.capabilities.economy = true;
    world.services.capabilities.world = true;

    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));

    kerosene.Press(gta6::kerosene::labels::kMorning);
    CHECK_EQ(clock.sets, 1);
    CHECK_EQ(clock.last_hours, 7.0);
    kerosene.Press(gta6::kerosene::labels::kSunset);
    CHECK_EQ(clock.sets, 2);
    CHECK_EQ(clock.last_hours, 19.0);
}

TEST(Page_ClockRowsRefuseWhenTheWorldSeamIsMissing) {
    Rig rig;  // services.world is null
    rig.kerosene.Press(gta6::kerosene::labels::kMorning);
    bool showed = false;
    for (const std::string& message : rig.kerosene.notifications) {
        if (message.find("Clock unavailable") != std::string::npos) showed = true;
    }
    CHECK(showed);
}

// ---- candidate build -------------------------------------------------------
// Probes, run 2026-12-15, each diff-verified then restored:
//   (a) HandleTable::Release never frees   -> both HandleTable_* tests
//   (b) DetectNativeGaps returns defaults  -> NativeGaps_CountsOnlyTheGapsThatExist
// cmake\deploy.bat --self-test is the scripted proof for staging: sentinel kept,
// repeat ok, tamper caught, missing ASI refused.

TEST(HandleTable_FreesSlotsSoEightCyclesDoNotExhaustIt) {
    struct Entity {
        std::uintptr_t value = 0;
        bool valid() const { return value != 0; }
        bool operator==(const Entity& other) const { return value == other.value; }
    };

    gta6::game::HandleTable<Entity, 8> table;
    for (std::uintptr_t i = 1; i <= 8; ++i) {
        const Entity entity{i};
        const int id = table.ToId(entity);
        CHECK(id > 0);
        CHECK(table.FromId(id) == entity);
        table.Release(id);
        CHECK(!table.FromId(id).valid());
    }
    // The ninth delivery is the one that used to fail for the life of the
    // process: a refused spawn that looked like an engine bug.
    CHECK(table.ToId(Entity{9}) > 0);
    CHECK_EQ(table.Used(), 1);
}

TEST(HandleTable_ReportsFullInsteadOfReusingALiveSlot) {
    struct Entity {
        std::uintptr_t value = 0;
        bool valid() const { return value != 0; }
        bool operator==(const Entity& other) const { return value == other.value; }
    };

    gta6::game::HandleTable<Entity, 8> table;
    int ids[8] = {};
    for (int i = 0; i < 8; ++i) {
        ids[i] = table.ToId(Entity{static_cast<std::uintptr_t>(i + 1)});
        CHECK(ids[i] > 0);
    }
    CHECK_EQ(table.ToId(Entity{99}), 0);
    CHECK_EQ(table.Used(), 8);

    table.Release(ids[3]);
    CHECK_EQ(table.Used(), 7);
    CHECK(table.ToId(Entity{99}) > 0);
}

TEST(HandleTable_FindNeverConsumesASlot) {
    // Ordinary car theft calls the target lookup for every distinct car. Before
    // Find existed, each lookup allocated a slot and none were released, so the
    // eighth car stole the last handle and delivery began refusing. Read-only
    // lookups must not allocate.
    struct Entity {
        std::uintptr_t value = 0;
        bool valid() const { return value != 0; }
        bool operator==(const Entity& other) const { return value == other.value; }
    };

    gta6::game::HandleTable<Entity, 2> table;
    CHECK_EQ(table.Find(Entity{1}), 0);
    CHECK_EQ(table.Used(), 0);
    const int first = table.Allocate(Entity{1});
    CHECK(first > 0);
    CHECK_EQ(table.Find(Entity{1}), first);
    CHECK_EQ(table.Used(), 1);

    // Find on an absent entity stays absent, and a full table answers 0 without
    // disturbing a live slot.
    CHECK_EQ(table.Find(Entity{2}), 0);
    CHECK_EQ(table.Used(), 1);
    CHECK(table.Allocate(Entity{2}) > 0);
    CHECK_EQ(table.Used(), 2);
    CHECK_EQ(table.Allocate(Entity{3}), 0);
    CHECK_EQ(table.Find(Entity{3}), 0);

    // Releasing the first slot frees exactly one, and the next allocation uses it.
    table.Release(first);
    const int third = table.Allocate(Entity{3});
    CHECK(third > 0);
    CHECK(table.Find(Entity{3}) == third);
}

TEST(NativeGaps_CountsOnlyTheGapsThatExist) {
    const gta6::game::NativeGaps gaps = gta6::game::DetectNativeGaps();
    CHECK_EQ(gaps.Missing(), 10);
    CHECK_EQ(gta6::game::NativeGaps::kTotal, 11);
    // The two corrections v2 named: a max-wanted setter does exist, and the
    // plain wanted setter does not.
    CHECK(gaps.max_wanted_level);
    CHECK(!gaps.set_wanted_level);

    // Two routes, one answer: the flags must agree with the bundled header.
    const std::string header =
        ReadWholeFile(std::string(GTAVI_SOURCE_DIR) +
                      "\\third_party\\vicehook\\inc\\natives.h");
    CHECK(!header.empty());
    CHECK(header.find("SET_MAX_WANTED_LEVEL") != std::string::npos);
    CHECK(header.find("IS_CUTSCENE_ACTIVE") == std::string::npos);
}

TEST(Wiring_RejectsAPropertyTableMissingAPermanentId) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("wiring_partial");
    const std::string dir = PrepareDataDir(root);
    WriteFixtureFile(dir + "locations.csv",
                     "id,source_id,name,x,y,z_source,radius_m,slots,price\n"
                     "garage.port_gellhorn,L2423,Banner Parking Garage,-1680.1,-695.5,ground,40,6,30000\n");

    fake::FakeKerosene kerosene;
    kerosene.data_dir = dir;
    fake::World world;
    world.services.economy = nullptr;
    world.services.persistence = nullptr;
    world.services.catalog = nullptr;
    world.services.leonida = nullptr;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services built = wiring.Build(&kerosene.api, world.services);
    CHECK(built.leonida == &wiring.leonida());
    CHECK(!wiring.leonida().valid());
    CHECK(std::strstr(wiring.leonida().Error(), "permanent") != nullptr);

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Page_TopUpNamesAFailedWrite) {
    Rig rig;
    rig.economy.fail_credit = true;
    rig.kerosene.Press(gta6::kerosene::labels::kAdd100k);
    bool named = false;
    for (const std::string& message : rig.kerosene.notifications) {
        if (message.find("could not be saved") != std::string::npos) named = true;
    }
    CHECK(named);
}

// ---- startup restore -------------------------------------------------------
// Probes, run 2026-12-14. Each mutation was diffed to prove it applied, then
// the suite was run, then the file was restored:
//   (a) Instance::Init stops calling Restore()      -> 6 restore/recovery tests
//   (b) GarageLedger stops retrying .bak            -> Garage_RecoversFromATruncatedPrimary
//   (c) FilePersistence reports TooLarge as Ok      -> Garage_OversizedLedgerIsBlockedNotParsed,
//                                                     Persistence_ReportsTooLargeInsteadOfAParsedPrefix
//   (d) Wallet::Refund ignores its Save() result    -> Intent_RefundWriteFailureBlocksBuyingAndKeepsTheIntent
//   (e) ReplayPurchaseIntent returns at entry       -> all three Intent_* tests
//   (f) SlowTick ignores its SaveState() result     -> Garage_SlowTickDoesNotLetMemoryAndDiskDiverge
//   (g) an unknown garage id fails the whole load   -> Garage_UnknownGarageIdIsQuarantinedNotFatal
// The restart test itself was written first and watched red for the stated
// reason (owned 0, stored 0) before any implementation landed.

// The release test, headless: buy through the page rows, destroy every object,
// build fresh ones on the same directory, and never call LoadState by hand.
TEST(Init_RestoresPaidGarageAndCar) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("wired_restart");
    int first_balance = 0;

    {
        WiredRig first(root);
        CHECK(first.wiring.wallet().AddFunds(1000000));
        first.kerosene.Press("Buy Port Gellhorn Garage ($30,000)");
        CHECK(first.node().garage().IsGarageOwned("garage.port_gellhorn"));

        // The list row: select the first listing as the player would.
        fake::ItemRecord* list = first.kerosene.FindMutable(gta6::kerosene::labels::kBuyVehicle);
        CHECK(list != nullptr);
        if (list != nullptr && list->int_fn != nullptr) list->int_fn(list->user, 0);
        CHECK_EQ(first.node().garage().RecordCount(), 1);
        first_balance = first.wiring.wallet().Balance();
        CHECK_EQ(first_balance, 1000000 - 30000 - 650000);
    }

    WiredRig second(root);
    CHECK_EQ(second.wiring.wallet().Balance(), first_balance);
    CHECK(second.node().garage().IsGarageOwned("garage.port_gellhorn"));
    CHECK_EQ(second.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
    CHECK(!second.node().garage().LedgerCorrupt());

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Garage_RecoversFromATruncatedPrimary) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("garage_truncated");
    {
        WiredRig rig(root);
        CHECK(rig.wiring.wallet().AddFunds(1000000));
        CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
        CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
        CHECK(rig.node().garage().SaveState());  // .bak now holds both purchases
    }

    const std::string dir = root + "\\addons\\com.classicgta.gtavi-restoration\\";
    // A crash mid-fwrite leaves a truncated, non-empty primary. This is the
    // shape the old fallback could not see: it looked only for zero bytes.
    WriteFixtureFile(dir + "garage.dat",
                     "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n");

    WiredRig second(root);
    CHECK_EQ(second.node().garage().LastLoad(), gta6::features::LoadOutcome::Recovered);
    CHECK(second.node().garage().IsGarageOwned("garage.port_gellhorn"));
    CHECK_EQ(second.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
    CHECK(!second.node().garage().LedgerCorrupt());
    CHECK(fs::exists(dir + "garage.dat.bak"));
    // The bad primary is discarded so the next write cannot poison the backup.
    CHECK(!fs::exists(dir + "garage.dat"));

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Garage_RecoversFromAZeroBytePrimary) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("garage_zero");
    {
        WiredRig rig(root);
        CHECK(rig.wiring.wallet().AddFunds(1000000));
        CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
        CHECK(rig.node().garage().SaveState());
    }

    const std::string dir = root + "\\addons\\com.classicgta.gtavi-restoration\\";
    WriteFixtureFile(dir + "garage.dat", "");

    WiredRig second(root);
    CHECK_EQ(second.node().garage().LastLoad(), gta6::features::LoadOutcome::Recovered);
    CHECK(second.node().garage().IsGarageOwned("garage.port_gellhorn"));

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Garage_BothCopiesCorruptBlocksAndLeavesThemAlone) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("garage_corrupt_both");
    const std::string dir = PrepareDataDir(root);
    WriteFixtureFile(dir + "garage.dat", "NOT A LEDGER AT ALL\n");
    WriteFixtureFile(dir + "garage.dat.bak", "ALSO NOT A LEDGER\n");
    const std::string primary_before = ReadWholeFile(dir + "garage.dat");

    WiredRig rig(root);
    CHECK_EQ(rig.node().garage().LastLoad(), gta6::features::LoadOutcome::Blocked);
    CHECK(rig.node().garage().LedgerCorrupt());
    CHECK_STR(ReadWholeFile(dir + "garage.dat"), primary_before);

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Garage_OversizedLedgerIsBlockedNotParsed) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("garage_oversized");
    const std::string dir = PrepareDataDir(root);
    const std::string huge(300 * 1024, 'X');
    WriteFixtureFile(dir + "garage.dat", huge.c_str());
    std::error_code ec;
    fs::remove(dir + "garage.dat.bak", ec);
    ec.clear();
    const std::string primary_before = ReadWholeFile(dir + "garage.dat");

    WiredRig rig(root);
    CHECK_EQ(rig.node().garage().LastLoad(), gta6::features::LoadOutcome::Blocked);
    CHECK(rig.node().garage().LedgerCorrupt());
    CHECK(std::strstr(rig.node().garage().LastLoadDetail(), "too large") != nullptr);
    CHECK_STR(ReadWholeFile(dir + "garage.dat"), primary_before);

    fs::remove_all(root, ec);
}

TEST(Garage_UnreadableLedgerIsBlocked) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("garage_unreadable");
    const std::string dir = PrepareDataDir(root);
    std::error_code ec;
    // A directory where the file should be: fopen fails with EACCES, not ENOENT.
    fs::create_directories(dir + "garage.dat", ec);
    fs::create_directories(dir + "garage.dat.bak", ec);

    WiredRig rig(root);
    CHECK_EQ(rig.node().garage().LastLoad(), gta6::features::LoadOutcome::Blocked);
    CHECK(rig.node().garage().LedgerCorrupt());
    CHECK(std::strstr(rig.node().garage().LastLoadDetail(), "unreadable") != nullptr);

    fs::remove_all(root, ec);
}

TEST(Garage_UnknownGarageIdIsQuarantinedNotFatal) {
    Rig rig;
    rig.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "GARAGE=garage.removed_by_a_patch\n"
        "VEH=garage.port_gellhorn|0|sultan|Stored|Shared|0\n"
        "RECORD_COUNT=4\nEND_OF_FILE\n";

    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Loaded);
    CHECK(rig.node().garage().IsGarageOwned("garage.port_gellhorn"));
    CHECK_EQ(rig.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
    CHECK_EQ(rig.node().garage().QuarantinedCount(), 1);

    const auto rejected = rig.world.persistence.files.find("garage.rejected");
    CHECK(rejected != rig.world.persistence.files.end());
    if (rejected != rig.world.persistence.files.end()) {
        CHECK(rejected->second.find("garage.removed_by_a_patch") != std::string::npos);
    }
}

TEST(Wallet_RecoversFromATruncatedPrimary) {
    fake::Persistence store;
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    CHECK(wallet.AddFunds(1000));
    CHECK(wallet.AddFunds(500));  // .bak now holds the 1000 state

    store.files["wallet.dat"] = "WALLET_SCHEMA=1\nBALANCE=7";  // truncated

    gta6::features::Wallet loaded;
    loaded.SetPersistence(&store);
    CHECK(loaded.Load());
    CHECK_EQ(loaded.Balance(), 1000);
    CHECK(!loaded.corrupt());
    CHECK(store.files.find("wallet.dat") == store.files.end());
}

TEST(Wallet_RefundReversesTheDebitAndLeavesEarningsAlone) {
    fake::Persistence store;
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    CHECK(wallet.AddFunds(1000));
    CHECK(wallet.TrySpend(300, "Test"));
    CHECK_EQ(wallet.Balance(), 700);
    CHECK_EQ(wallet.TotalSpent(), 300);

    CHECK_EQ(wallet.Refund(300, "TestRefund"), gta6::ports::RefundResult::Refunded);
    CHECK_EQ(wallet.Balance(), 1000);
    CHECK_EQ(wallet.TotalSpent(), 0);
    // A refund is not income: lifetime earnings must not move.
    CHECK_EQ(wallet.TotalEarned(), 0);

    gta6::features::Wallet reloaded;
    reloaded.SetPersistence(&store);
    CHECK(reloaded.Load());
    CHECK_EQ(reloaded.Balance(), 1000);
    CHECK_EQ(reloaded.TotalSpent(), 0);
    CHECK_EQ(reloaded.TotalEarned(), 0);
}

TEST(Garage_LedgerWriteFailureRefundsWithoutInflatingEarnings) {
    LedgerRig rig;
    rig.store.fail_write_name = gta6::features::GarageLedger::kFileName;

    const auto result = rig.garage->TryBuyGarage("garage.port_gellhorn");
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(std::strstr(result.message, "cash refunded") != nullptr);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    CHECK_EQ(rig.wallet.TotalSpent(), 0);
    CHECK_EQ(rig.wallet.TotalEarned(), 0);
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) ==
          rig.store.files.end());

    // The debit is reversed on disk too, not only in memory.
    rig.store.fail_write_name.clear();
    gta6::features::Wallet reloaded;
    reloaded.SetPersistence(&rig.store);
    CHECK(reloaded.Load());
    CHECK_EQ(reloaded.Balance(), 1000000);
    CHECK(!reloaded.corrupt());
}

TEST(Intent_CrashBetweenDebitAndLedgerIsRefundedOnce) {
    LedgerRig rig;
    CHECK(rig.wallet.TrySpend(30000, "BuyGarage"));  // debit landed; ledger never did
    rig.store.files[gta6::features::GarageLedger::kIntentFileName] =
        "PURCHASE_SCHEMA=1\nSTATE=DEBITED\nOP=GARAGE\nITEM=garage.port_gellhorn\n"
        "GARAGE=\nSLOT=-1\nPRICE=30000\n";

    auto first = rig.MakeLedger();
    CHECK_EQ(first->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) ==
          rig.store.files.end());

    // The intent is gone, so a second launch cannot refund it again.
    auto again = rig.MakeLedger();
    CHECK_EQ(again->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
}

TEST(Intent_CompletedPurchaseIsDeletedNotRefunded) {
    LedgerRig rig;
    CHECK(rig.wallet.SetBalance(970000));  // the charge already happened
    rig.store.files["garage.dat"] =
        "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "RECORD_COUNT=2\nEND_OF_FILE\n";
    rig.store.files[gta6::features::GarageLedger::kIntentFileName] =
        "PURCHASE_SCHEMA=1\nSTATE=DEBITED\nOP=GARAGE\nITEM=garage.port_gellhorn\n"
        "GARAGE=\nSLOT=-1\nPRICE=30000\n";

    auto ledger = rig.MakeLedger();
    CHECK_EQ(ledger->LoadState(), gta6::features::LoadOutcome::Loaded);
    CHECK_EQ(rig.wallet.Balance(), 970000);
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) ==
          rig.store.files.end());
}

TEST(Intent_RefundWriteFailureBlocksBuyingAndKeepsTheIntent) {
    LedgerRig rig;
    CHECK(rig.wallet.TrySpend(30000, "BuyGarage"));
    rig.store.files[gta6::features::GarageLedger::kIntentFileName] =
        "PURCHASE_SCHEMA=1\nSTATE=DEBITED\nOP=GARAGE\nITEM=garage.port_gellhorn\n"
        "GARAGE=\nSLOT=-1\nPRICE=30000\n";
    rig.store.fail_write_name = gta6::features::Wallet::kFileName;

    auto first = rig.MakeLedger();
    CHECK_EQ(first->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK(first->PurchasesBlocked());
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) !=
          rig.store.files.end());
    const auto refused = first->TryBuyGarage("garage.port_gellhorn");
    CHECK_EQ(refused.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(std::strstr(refused.message, "blocked") != nullptr);

    // A later launch can write again: the refund lands exactly once.
    rig.store.fail_write_name.clear();
    auto second = rig.MakeLedger();
    CHECK_EQ(second->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK(!second->PurchasesBlocked());
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) ==
          rig.store.files.end());
}

TEST(Intent_PendingWithoutADebitIsDroppedNotRefunded) {
    // The intent is written before the debit. If the wallet write never landed,
    // the record says PENDING and the next launch must delete it, not credit.
    LedgerRig rig;
    rig.store.files[gta6::features::GarageLedger::kIntentFileName] =
        "PURCHASE_SCHEMA=1\nSTATE=PENDING\nOP=GARAGE\nITEM=garage.port_gellhorn\n"
        "GARAGE=\nSLOT=-1\nPRICE=30000\n";

    auto ledger = rig.MakeLedger();
    CHECK_EQ(ledger->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) ==
          rig.store.files.end());
}

TEST(Intent_FailedSpendWithAnUndelatableIntentIsNotRefunded) {
    LedgerRig rig;
    rig.store.files[gta6::features::GarageLedger::kIntentFileName] =
        "PURCHASE_SCHEMA=1\nSTATE=PENDING\nOP=GARAGE\nITEM=garage.port_gellhorn\n"
        "GARAGE=\nSLOT=-1\nPRICE=30000\n";
    rig.store.fail_remove = true;

    auto ledger = rig.MakeLedger();
    CHECK_EQ(ledger->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);  // no debit, so no refund
}

TEST(Intent_StaleBackupIsNeverReplayed) {
    // .bak is a previous version of some intent. Only the primary may authorise
    // a refund, or a stale record returns money twice.
    LedgerRig rig;
    rig.store.files[std::string(gta6::features::GarageLedger::kIntentFileName) + ".bak"] =
        "PURCHASE_SCHEMA=1\nSTATE=DEBITED\nOP=GARAGE\nITEM=garage.port_gellhorn\n"
        "GARAGE=\nSLOT=-1\nPRICE=30000\n";

    auto ledger = rig.MakeLedger();
    CHECK_EQ(ledger->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
}

TEST(Wallet_ZeroBytePrimaryRecoversAndDropsThePoisonFile) {
    fake::Persistence store;
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    CHECK(wallet.AddFunds(1000));
    CHECK(wallet.AddFunds(500));  // .bak holds the 1000 state
    store.files["wallet.dat"] = "";

    gta6::features::Wallet loaded;
    loaded.SetPersistence(&store);
    CHECK(loaded.Load());
    CHECK_EQ(loaded.Balance(), 1000);
    // The zero-byte primary must be gone, or the next write rotates it over
    // the .bak that just recovered the balance.
    CHECK(store.files.find("wallet.dat") == store.files.end());
    CHECK(store.files.find("wallet.dat.bak") != store.files.end());

    CHECK(loaded.AddFunds(1));
    const auto bak = store.files.find("wallet.dat.bak");
    CHECK(bak != store.files.end());
    if (bak != store.files.end()) {
        CHECK(bak->second.find("BALANCE=1000") != std::string::npos);
    }
}

TEST(Wallet_RefusesABalanceItsOwnParserWouldReject) {
    fake::Persistence store;
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    CHECK(wallet.SetBalance(99000000));
    CHECK(wallet.AddFunds(1000000));  // exactly the ceiling: allowed
    CHECK_EQ(wallet.Balance(), 100000000);
    CHECK(!wallet.AddFunds(1));        // one over: refused, not written
    wallet.Credit(1, "TopUp");         // same ceiling on the menu top-up path
    CHECK_EQ(wallet.Balance(), 100000000);

    gta6::features::Wallet reloaded;
    reloaded.SetPersistence(&store);
    CHECK(reloaded.Load());  // the writer never produced a file the reader rejects
    CHECK_EQ(reloaded.Balance(), 100000000);
}

TEST(Call_DeliversTheFirstStoredCarAndTheRowSaysSo) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("cheetah").ok());  // listing 0
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());   // listing 1

    // The player selects the second list entry; Call still delivers the first
    // stored record, and the row now says exactly that.
    const fake::ItemRecord* list = rig.kerosene.FindMutable(gta6::kerosene::labels::kBuyVehicle);
    CHECK(list != nullptr);
    if (list != nullptr && list->int_fn != nullptr) list->int_fn(list->user, 1);
    const fake::ItemRecord* call = rig.kerosene.Find(gta6::kerosene::labels::kCallVehicle);
    CHECK(call != nullptr);
    if (call != nullptr) {
        CHECK(call->description.find("first stored car") != std::string::npos);
    }

    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
    const auto* first = rig.node().garage().RecordAt(0);
    const auto* second = rig.node().garage().RecordAt(1);
    CHECK(first != nullptr && second != nullptr);
    if (first != nullptr && second != nullptr) {
        CHECK_STR(first->model_id, "cheetah");
        CHECK_EQ(first->state, gta6::features::VehicleState::Out);
        CHECK_STR(second->model_id, "sultan");
        CHECK_EQ(second->state, gta6::features::VehicleState::Stored);
    }
}

TEST(Money_ClaimRefundFailureIsReported) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
    rig.world.vehicle.alive = false;
    rig.node().garage().SlowTick(1000);
    CHECK_EQ(rig.node().garage().DestroyedCount(), 1);

    // The debit lands, the ledger write fails, and the refund write fails too.
    rig.world.persistence.fail_write_name = gta6::features::GarageLedger::kFileName;
    rig.economy.fail_refund = true;
    const auto result = rig.node().garage().TryPayInsuranceClaim();
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(std::strstr(result.message, "could not be refunded") != nullptr);
    CHECK_EQ(rig.node().garage().DestroyedCount(), 1);
}

TEST(Garage_SlowTickDoesNotLetMemoryAndDiskDiverge) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());

    // An Online transition drops the runtime handle and leaves the record Out.
    rig.world.player.online = true;
    rig.node().garage().SlowTick(1000);
    rig.world.player.online = false;

    // The normalising write fails: memory must keep saying Out, matching disk.
    rig.world.persistence.fail_write_name = gta6::features::GarageLedger::kFileName;
    rig.node().garage().SlowTick(2000);
    CHECK(rig.node().garage().RecordAt(0) != nullptr);
    if (rig.node().garage().RecordAt(0) != nullptr) {
        CHECK_EQ(rig.node().garage().RecordAt(0)->state, gta6::features::VehicleState::Out);
    }

    rig.world.persistence.fail_write_name.clear();
    rig.node().garage().SlowTick(3000);
    CHECK(rig.node().garage().RecordAt(0) != nullptr);
    if (rig.node().garage().RecordAt(0) != nullptr) {
        CHECK_EQ(rig.node().garage().RecordAt(0)->state, gta6::features::VehicleState::Stored);
    }
}

TEST(Init_RestoresTheShippedBannerAndFutoAtSixtyOneThousand) {
    // The release arithmetic, over the files that ship: $100,000 - Banner
    // $30,000 - Futo $9,000 = $61,000, before and after a full restart.
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("wired_release");
    const std::string dir = PrepareDataDir(root);
    std::error_code ec;
    fs::copy_file(std::string(GTAVI_SOURCE_DIR) + "\\data\\leonida\\locations.csv",
                  dir + "locations.csv", fs::copy_options::overwrite_existing, ec);
    CHECK(!ec);
    fs::copy_file(std::string(GTAVI_SOURCE_DIR) + "\\data\\leonida\\catalogue.csv",
                  dir + "catalogue.csv", fs::copy_options::overwrite_existing, ec);
    CHECK(!ec);
    WriteFixtureFile(root + "\\vehicles.txt",
                     "Coupes & Sedans|futo\nSuper|cheetah\nSports|sultan\n"
                     "Motorcycles & Bicycles|bati\nCoupes & Sedans|tailgater\n");

    {
        WiredRig first(root, false);
        CHECK(first.wiring.wallet().AddFunds(100000));
        first.kerosene.Press("Buy Banner Parking Garage ($30,000)");
        CHECK(first.node().garage().IsGarageOwned("garage.port_gellhorn"));

        int futo_index = -1;
        for (int i = 0; i < first.node().garage().ListingCount(); ++i) {
            const gta6::features::Listing* listing = first.node().garage().ListingAt(i);
            if (listing != nullptr && std::strcmp(listing->model_id, "futo") == 0) futo_index = i;
        }
        CHECK(futo_index >= 0);
        fake::ItemRecord* list = first.kerosene.FindMutable(gta6::kerosene::labels::kBuyVehicle);
        CHECK(list != nullptr);
        if (list != nullptr && list->int_fn != nullptr && futo_index >= 0) {
            list->int_fn(list->user, futo_index);
        }
        CHECK_EQ(first.wiring.wallet().Balance(), 61000);
    }

    WiredRig second(root, false);
    CHECK_EQ(second.wiring.wallet().Balance(), 61000);
    CHECK(second.node().garage().IsGarageOwned("garage.port_gellhorn"));
    CHECK_EQ(second.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
    const auto* record = second.node().garage().RecordAt(0);
    CHECK(record != nullptr);
    if (record != nullptr) CHECK_STR(record->model_id, "futo");

    fs::remove_all(root, ec);
}

TEST(LoadState_DoesNotCharge_OnHandCopiedFiles) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    rig.node().garage().TryBuyVehicle("sultan");
    rig.node().garage().TryCallPersonalVehicle();
    CHECK(rig.node().garage().HasActiveOut());

    Rig restarted;
    restarted.world.persistence.files = rig.world.persistence.files;
    CHECK_EQ(restarted.node().garage().LoadState(), gta6::features::LoadOutcome::Loaded);

    CHECK_EQ(restarted.node().garage().StoredCount(gta6::features::Owner::Unknown, true), 1);
    CHECK(!restarted.node().garage().HasActiveOut());
    CHECK_EQ(restarted.node().garage().PendingClaimFee(), 0);
    CHECK_EQ(restarted.economy.cash, 0);
}

TEST(Garage_150_CorruptLedgerRefusesLoadAndBlocksEveryOperation) {
    Rig rig;
    // A structurally valid ledger with one bad field: a known garage and model,
    // but a state word that is not one of the three. This isolates the state
    // parser; an unknown garage is rejected by two separate checks, which would
    // mask which one fired.
    rig.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=2\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "VEH=garage.port_gellhorn|0|sultan|Corrupted|Shared|0\n"
        "RECORD_COUNT=3\nEND_OF_FILE\n";
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Blocked);
    CHECK(rig.node().garage().corrupt());

    rig.economy.cash = 1000000;
    CHECK_EQ(rig.node().garage().TryBuyVehicle("sultan").status,
             gta6::features::OpStatus::LedgerCorrupt);
    CHECK_EQ(rig.node().garage().TryBuyGarage("garage.port_gellhorn").status,
             gta6::features::OpStatus::LedgerCorrupt);
    CHECK_EQ(rig.node().garage().TryCallPersonalVehicle().status,
             gta6::features::OpStatus::LedgerCorrupt);
    CHECK_EQ(rig.node().garage().TryPayInsuranceClaim().status,
             gta6::features::OpStatus::LedgerCorrupt);
}

TEST(Garage_DuplicateSlotOnDiskIsRejected) {
    Rig rig;
    rig.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=2\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "VEH=garage.port_gellhorn|0|sultan|Stored|Shared|0\n"
        "VEH=garage.port_gellhorn|0|sultan|Stored|Shared|0\n"
             "RECORD_COUNT=4\nEND_OF_FILE\n";
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Blocked);
    CHECK(rig.node().garage().corrupt());
}

TEST(Garage_ParserRefusesALineCapTruncation) {
    // 160 non-empty lines is the cap. A file with more must be refused, not
    // parsed to the cap and called corrupt.
    // The first 160 lines are a complete, valid ledger; the trailing line is
    // only reachable if the cap silently parses a prefix.
    std::string text = "GARAGE_SCHEMA=3\nSLOT=addon_default\n";
    for (int i = 0; i < 156; ++i) text += "GARAGE=garage.port_gellhorn\n";
    text += "RECORD_COUNT=157\nEND_OF_FILE\nJUNK=1\n";

    Rig rig;
    rig.world.persistence.files["garage.dat"] = text;
    const std::string before = rig.world.persistence.files["garage.dat"];
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Blocked);
    CHECK_STR(rig.world.persistence.files["garage.dat"], before);
}

TEST(Garage_ParserRefusesASeventhVehicleField) {
    Rig rig;
    rig.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "VEH=garage.port_gellhorn|0|sultan|Stored|Shared|0|extra\n"
        "RECORD_COUNT=3\nEND_OF_FILE\n";
    const std::string before = rig.world.persistence.files["garage.dat"];
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Blocked);
    CHECK_STR(rig.world.persistence.files["garage.dat"], before);
}

TEST(Garage_SplitVehicleFieldsStaysInsideItsRows) {
    // A VEH field longer than its row used to be written past parts[5] and only
    // refused when its delimiter finally arrived. Canaries on both sides make
    // that write visible without relying on a crash.
    struct Guarded {
        unsigned char pre[16];
        char parts[6][64];
        unsigned char post[16];
    };
    static Guarded g;
    std::memset(&g, 0xCC, sizeof g);

    std::string line = "garage.port_gellhorn|0|sultan|Stored|Shared|";
    line.append(65, 'x');  // one past the 64-byte sixth field row
    CHECK(!gta6::features::GarageLedger::SplitVehicleFields(line.data(), line.size(), g.parts));
    for (int i = 0; i < 16; ++i) {
        CHECK(g.pre[i] == 0xCC);
        CHECK(g.post[i] == 0xCC);
    }

    // The same shape, well formed, still splits into the six documented fields.
    const char* ok = "garage.port_gellhorn|0|sultan|Stored|Shared|0";
    std::memset(g.parts, 0, sizeof g.parts);
    CHECK(gta6::features::GarageLedger::SplitVehicleFields(ok, std::strlen(ok), g.parts));
    CHECK(std::strcmp(g.parts[0], "garage.port_gellhorn") == 0);
    CHECK(std::strcmp(g.parts[2], "sultan") == 0);
    CHECK(std::strcmp(g.parts[5], "0") == 0);

    // And Parse really routes a VEH line through it: a field one byte past the
    // row must be refused by the reader, not accepted as a short one.
    std::string text = "GARAGE_SCHEMA=3\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n";
    text += "VEH=garage.port_gellhorn|0|sultan|Stored|Shared|";
    text.append(65, 'x');
    text += "\nRECORD_COUNT=1\nEND_OF_FILE\n";
    Rig rig;
    rig.world.persistence.files["garage.dat"] = text;
    const std::string before = rig.world.persistence.files["garage.dat"];
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Blocked);
    CHECK_STR(rig.world.persistence.files["garage.dat"], before);
}

TEST(Garage_ParserRefusesASlotNumberThatCouldOverflow) {
    // The outcome-level check (a huge or wrapped slot) is also caught by the
    // range check, so the overflow guard itself is pinned on the parser.
    int slot = -1;
    CHECK(!gta6::features::GarageLedger::ParseSlotText("123456789012", &slot));
    CHECK(!gta6::features::GarageLedger::ParseSlotText("101", &slot));
    CHECK(!gta6::features::GarageLedger::ParseSlotText("", &slot));
    CHECK(!gta6::features::GarageLedger::ParseSlotText("1x", &slot));
    CHECK(gta6::features::GarageLedger::ParseSlotText("0", &slot));
    CHECK_EQ(slot, 0);
    CHECK(gta6::features::GarageLedger::ParseSlotText("20", &slot));
    CHECK_EQ(slot, 20);
}

TEST(Garage_MultipleOutRecordsOnDiskAreRejected) {
    Rig rig;
    rig.world.persistence.files["garage.dat"] =
        "GARAGE_SCHEMA=2\nSLOT=addon_default\nGARAGE=garage.port_gellhorn\n"
        "VEH=garage.port_gellhorn|0|sultan|Out|Shared|0\n"
        "VEH=garage.port_gellhorn|1|sultan|Out|Shared|0\n"
        "RECORD_COUNT=4\nEND_OF_FILE\n";
    CHECK_EQ(rig.node().garage().LoadState(), gta6::features::LoadOutcome::Blocked);
}

TEST(Garage_143_OnlineBlocksEveryGarageOperation) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.world.player.online = true;

    CHECK_EQ(rig.node().garage().TryBuyGarage("garage.port_gellhorn").status,
             gta6::features::OpStatus::BlockedInOnline);
    CHECK_EQ(rig.node().garage().TryBuyVehicle("sultan").status,
             gta6::features::OpStatus::BlockedInOnline);
    CHECK_EQ(rig.node().garage().TryCallPersonalVehicle().status,
             gta6::features::OpStatus::BlockedInOnline);
    CHECK_EQ(rig.node().garage().TryStoreActiveVehicle().status,
             gta6::features::OpStatus::BlockedInOnline);
    CHECK_EQ(rig.node().garage().TryPayInsuranceClaim().status,
             gta6::features::OpStatus::BlockedInOnline);
    CHECK_EQ(rig.world.vehicle.spawn_calls, 0);
}

TEST(Garage_SaveCurrentVehicleValidatesTheModelToken) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.node().garage().TryBuyGarage("garage.port_gellhorn");

    CHECK_EQ(rig.node().garage().TrySaveCurrentVehicleToGarage().status,
             gta6::features::OpStatus::NotInVehicle);

    rig.world.vehicle.in_vehicle = true;
    rig.world.vehicle.current_vehicle = 77;
    rig.world.vehicle.current_model = "bad model!";
    CHECK_EQ(rig.node().garage().TrySaveCurrentVehicleToGarage().status,
             gta6::features::OpStatus::UnknownVehicleModel);

    rig.world.vehicle.current_model = "ignus_2";
    CHECK_EQ(rig.node().garage().TrySaveCurrentVehicleToGarage().status,
             gta6::features::OpStatus::UnknownVehicleModel);
    CHECK_EQ(rig.node().garage().RecordCount(), 0);

    rig.world.vehicle.current_model = "sultan";
    CHECK(rig.node().garage().TrySaveCurrentVehicleToGarage().ok());
    CHECK_EQ(rig.node().garage().RecordCount(), 1);

    // Re-entering the same car must not fill the remaining slots with clones.
    CHECK_EQ(rig.node().garage().TrySaveCurrentVehicleToGarage().status,
             gta6::features::OpStatus::AlreadyTracked);
    CHECK_EQ(rig.node().garage().RecordCount(), 1);
}

// ---- blackjack  (C# 55-58, 83-85) -------------------------------------------

TEST(Blackjack_BlackjackPaysThreeToTwo) {
    Rig rig;
    rig.economy.cash = 1000;
    auto& bj = rig.node().blackjack();
    bj.ForceNextCard(1, gta6::features::Suit::Spades);
    bj.ForceNextCard(6, gta6::features::Suit::Clubs);
    bj.ForceNextCard(13, gta6::features::Suit::Hearts);
    bj.ForceNextCard(5, gta6::features::Suit::Diamonds);

    CHECK(bj.Deal(100));
    CHECK_EQ(bj.status(), gta6::features::HandStatus::Settled);
    CHECK_EQ(bj.outcome(), gta6::features::Outcome::PlayerBlackjack);
    CHECK_EQ(bj.payout(), 150);
    CHECK_EQ(rig.economy.cash, 1150);
}

TEST(Blackjack_BustLosesTheStake) {
    Rig rig;
    rig.economy.cash = 1000;
    auto& bj = rig.node().blackjack();
    bj.ForceNextCard(10, gta6::features::Suit::Spades);
    bj.ForceNextCard(10, gta6::features::Suit::Clubs);
    bj.ForceNextCard(6, gta6::features::Suit::Hearts);
    bj.ForceNextCard(6, gta6::features::Suit::Diamonds);

    CHECK(bj.Deal(100));
    CHECK_EQ(bj.status(), gta6::features::HandStatus::Playing);
    bj.ForceNextCard(10, gta6::features::Suit::Spades);
    CHECK(bj.Hit());

    CHECK_EQ(bj.outcome(), gta6::features::Outcome::DealerWins);
    CHECK_EQ(rig.economy.cash, 900);
}

TEST(Blackjack_PushReturnsTheStake) {
    Rig rig;
    rig.economy.cash = 1000;
    auto& bj = rig.node().blackjack();
    bj.ForceNextCard(10, gta6::features::Suit::Spades);
    bj.ForceNextCard(10, gta6::features::Suit::Clubs);
    bj.ForceNextCard(9, gta6::features::Suit::Hearts);
    bj.ForceNextCard(9, gta6::features::Suit::Diamonds);

    CHECK(bj.Deal(100));
    CHECK(bj.Stand());
    CHECK_EQ(bj.outcome(), gta6::features::Outcome::Push);
    CHECK_EQ(bj.payout(), 0);
    CHECK_EQ(rig.economy.cash, 1000);
}

TEST(Blackjack_RejectsBetsOutsideTheRange) {
    Rig rig;
    rig.economy.cash = 1000;
    auto& bj = rig.node().blackjack();
    CHECK(!bj.Deal(50));
    CHECK(!bj.Deal(501));
    CHECK_EQ(rig.economy.cash, 1000);
}

TEST(Blackjack_RejectsABetTheWalletCannotCover) {
    Rig rig;
    rig.economy.cash = 150;
    CHECK(!rig.node().blackjack().Deal(500));
    CHECK_EQ(rig.economy.cash, 150);
}

TEST(Blackjack_DoubleDownNeedsTwoCards) {
    Rig rig;
    rig.economy.cash = 1000;
    auto& bj = rig.node().blackjack();
    bj.ForceNextCard(2, gta6::features::Suit::Spades);
    bj.ForceNextCard(2, gta6::features::Suit::Clubs);
    bj.ForceNextCard(3, gta6::features::Suit::Hearts);
    bj.ForceNextCard(3, gta6::features::Suit::Diamonds);

    CHECK(bj.Deal(100));
    bj.ForceNextCard(2, gta6::features::Suit::Spades);
    CHECK(bj.Hit());
    CHECK(!bj.DoubleDown());
}

// ---- stocks  (C# 42-46, 114) ------------------------------------------------

TEST(Stocks_BuyDebitsAndSellCredits) {
    Rig rig;
    rig.economy.cash = 10000;
    auto& st = rig.node().stocks();
    const int price = st.PriceAt(0);

    const auto buy = st.Buy(st.SymbolAt(0), 10);
    CHECK(buy.ok());
    CHECK_EQ(rig.economy.cash, 10000 - price * 10);
    CHECK_EQ(st.HoldingsAt(0), 10);

    const auto sell = st.Sell(st.SymbolAt(0), 10);
    CHECK(sell.ok());
    CHECK_EQ(rig.economy.cash, 10000);
    CHECK_EQ(st.HoldingsAt(0), 0);
}

TEST(Stocks_CannotSellMoreThanHeld) {
    Rig rig;
    rig.economy.cash = 10000;
    auto& st = rig.node().stocks();
    CHECK_EQ(st.Sell(st.SymbolAt(0), 10).status, gta6::features::StockStatus::NotEnoughShares);
    CHECK_EQ(rig.economy.cash, 10000);
}

TEST(Stocks_UnknownTickerAndBadQuantityRejected) {
    Rig rig;
    rig.economy.cash = 10000;
    auto& st = rig.node().stocks();
    CHECK_EQ(st.Buy("NOPE", 10).status, gta6::features::StockStatus::UnknownTicker);
    CHECK_EQ(st.Buy(st.SymbolAt(0), 0).status, gta6::features::StockStatus::BadQuantity);
    CHECK_EQ(rig.economy.cash, 10000);
}

TEST(Stocks_TicksAreDeterministicAndNeverGoNonPositive) {
    // Reseeding replays the same swing sequence, but a price is state: advancing
    // twice from the same seed moves from the twice-moved price. Determinism is
    // therefore two fresh engines with the same seed starting from the same
    // catalogue, which is what this compares.
    Rig a;
    Rig b;
    a.node().stocks().Seed(99u);
    b.node().stocks().Seed(99u);
    for (int i = 0; i < 5; ++i) {
        a.node().stocks().AdvanceTick();
        b.node().stocks().AdvanceTick();
    }
    CHECK_EQ(a.node().stocks().PriceAt(0), b.node().stocks().PriceAt(0));
    CHECK_EQ(a.node().stocks().PriceAt(1), b.node().stocks().PriceAt(1));

    auto& st = a.node().stocks();

    for (int i = 0; i < 400; ++i) {
        st.AdvanceTick();
        for (int t = 0; t < st.TickerCount(); ++t) CHECK(st.PriceAt(t) >= 1);
    }
}

TEST(Stocks_FreshDefaultWhenAbsent) {
    const std::string root = FreshScratch("stocks_fresh");
    WiredRig rig(root);
    auto& st = rig.node().stocks();
    CHECK_EQ(st.TickerCount(), 3);
    CHECK_EQ(st.PriceAt(0), 120);
    CHECK_EQ(st.PriceAt(1), 75);
    CHECK_EQ(st.PriceAt(2), 240);
    CHECK_EQ(st.HoldingsAt(0), 0);
    CHECK_EQ(st.TotalSpent(), 0);
    CHECK_EQ(st.Realised(), 0);
    CHECK(!st.corrupt());
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

TEST(Stocks_PortfolioRoundTripsAcrossRestart) {
    const std::string root = FreshScratch("stocks_roundtrip");
    int prices_after[3] = {};
    int buy_price = 0;
    int sell_price = 0;
    {
        WiredRig first(root);
        CHECK(first.wiring.wallet().AddFunds(100000));
        auto& st = first.node().stocks();
        buy_price = st.PriceAt(0);
        CHECK_EQ(st.Buy(st.SymbolAt(0), 10).status,
                 gta6::features::StockStatus::Succeeded);
        st.AdvanceTick();
        sell_price = st.PriceAt(0);
        CHECK_EQ(st.Sell(st.SymbolAt(0), 4).status,
                 gta6::features::StockStatus::Succeeded);
        CHECK_EQ(st.HoldingsAt(0), 6);
        prices_after[0] = st.PriceAt(0);
        prices_after[1] = st.PriceAt(1);
        prices_after[2] = st.PriceAt(2);
    }

    WiredRig second(root);
    auto& st = second.node().stocks();
    CHECK_EQ(st.TickerCount(), 3);
    CHECK_EQ(st.HoldingsAt(0), 6);
    CHECK_EQ(st.PriceAt(0), prices_after[0]);
    CHECK_EQ(st.PriceAt(1), prices_after[1]);
    CHECK_EQ(st.PriceAt(2), prices_after[2]);
    CHECK_EQ(st.TotalSpent(), buy_price * 10);
    CHECK_EQ(st.Realised(), sell_price * 4);
    CHECK(!st.corrupt());
    CHECK_EQ(second.wiring.wallet().Balance(), 100000 - buy_price * 10 + sell_price * 4);
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

TEST(Stocks_RecoverFromATruncatedPrimary) {
    const std::string root = FreshScratch("stocks_bak");
    const std::string dir = PrepareDataDir(root);
    const char* good =
        "STOCKS_SCHEMA=1\n"
        "RNG=4242\n"
        "SPENT=1200\n"
        "REALISED=300\n"
        "TICKERS=3\n"
        "TICKER=LCN1|130|10\n"
        "TICKER=LCN2|75|0\n"
        "TICKER=BETA|240|0\n";
    WriteFixtureFile(dir + "stocks.dat.bak", good);
    WriteFixtureFile(dir + "stocks.dat", "STOCKS_SCHEMA=1\nRNG=4");

    WiredRig rig(root, false);
    auto& st = rig.node().stocks();
    CHECK(!st.corrupt());
    CHECK_EQ(st.PriceAt(0), 130);
    CHECK_EQ(st.HoldingsAt(0), 10);
    CHECK_EQ(st.TotalSpent(), 1200);
    CHECK_EQ(st.Realised(), 300);
    // The bad primary must be removed so the next save does not rotate it over
    // the backup that just saved the portfolio.
    namespace fs = std::filesystem;
    CHECK(!fs::exists(fs::path(dir + "stocks.dat")));
    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Stocks_CorruptLedgerRefusesTrading) {
    std::map<std::string, std::string> files;
    files["stocks.dat"] =
        "STOCKS_SCHEMA=1\nRNG=not-a-number\nSPENT=0\nREALISED=0\nTICKERS=0\n";
    StoredRig rig(files);
    auto& st = rig.node().stocks();
    CHECK(st.corrupt());
    rig.economy.cash = 10000;

    const auto buy = st.Buy(st.SymbolAt(0), 10);
    CHECK_EQ(buy.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK(std::strstr(buy.message, "corrupt") != nullptr);
    CHECK_EQ(st.HoldingsAt(0), 0);
    CHECK_EQ(rig.economy.cash, 10000);

    const auto sell = st.Sell(st.SymbolAt(0), 10);
    CHECK_EQ(sell.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK_EQ(rig.economy.cash, 10000);

    st.AdvanceTick();
    CHECK_EQ(st.PriceAt(0), 120);
}

TEST(Stocks_LoadIgnoresUnknownTickersAndKeepsMissingDefaults) {
    std::map<std::string, std::string> files;
    files["stocks.dat"] =
        "STOCKS_SCHEMA=1\nRNG=4242\nSPENT=1200\nREALISED=0\nTICKERS=2\n"
        "TICKER=LCN1|130|10\n"
        "TICKER=NOPE|50|5\n";
    StoredRig rig(files);
    auto& st = rig.node().stocks();
    CHECK(!st.corrupt());
    CHECK_EQ(st.TickerCount(), 3);
    CHECK_EQ(st.FindTicker("NOPE"), -1);
    CHECK_EQ(st.PriceAt(0), 130);
    CHECK_EQ(st.HoldingsAt(0), 10);
    // Missing rows keep their seeded defaults instead of vanishing.
    CHECK_EQ(st.PriceAt(1), 75);
    CHECK_EQ(st.HoldingsAt(1), 0);
    CHECK_EQ(st.PriceAt(2), 240);
    CHECK_EQ(st.TotalSpent(), 1200);
}

TEST(Stocks_WriteFailureRollsBackBuySellAndTick) {
    Rig rig;
    rig.economy.cash = 10000;
    auto& st = rig.node().stocks();
    const int price0 = st.PriceAt(0);
    const int price1 = st.PriceAt(1);
    rig.world.persistence.fail_write_name = "stocks.dat";

    const auto failed_buy = st.Buy(st.SymbolAt(0), 10);
    CHECK_EQ(failed_buy.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK(std::strstr(failed_buy.message, "could not be saved") != nullptr);
    CHECK_EQ(st.HoldingsAt(0), 0);
    CHECK_EQ(st.TotalSpent(), 0);
    CHECK_EQ(rig.economy.cash, 10000);
    CHECK_EQ(rig.economy.refund_calls, 1);

    st.AdvanceTick();
    CHECK_EQ(st.PriceAt(0), price0);
    CHECK_EQ(st.PriceAt(1), price1);

    rig.world.persistence.fail_write_name.clear();
    CHECK_EQ(st.Buy(st.SymbolAt(0), 10).status,
             gta6::features::StockStatus::Succeeded);
    const int cash_after_buy = rig.economy.cash;

    rig.world.persistence.fail_write_name = "stocks.dat";
    const auto failed_sell = st.Sell(st.SymbolAt(0), 10);
    CHECK_EQ(failed_sell.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK(std::strstr(failed_sell.message, "could not be saved") != nullptr);
    CHECK_EQ(st.HoldingsAt(0), 10);
    CHECK_EQ(st.Realised(), 0);
    CHECK_EQ(rig.economy.cash, cash_after_buy);
    CHECK_EQ(rig.economy.spend_calls, 2);  // failed buy, successful buy
    CHECK_EQ(rig.economy.credit_calls, 1);
    CHECK_EQ(rig.economy.reverse_credit_calls, 1);
}

TEST(Stocks_AdvanceTickPersistsAcrossRestart) {
    const std::string root = FreshScratch("stocks_tick");
    int expected[3] = {};
    {
        WiredRig first(root);
        auto& st = first.node().stocks();
        st.AdvanceTick();
        st.AdvanceTick();
        expected[0] = st.PriceAt(0);
        expected[1] = st.PriceAt(1);
        expected[2] = st.PriceAt(2);
    }

    WiredRig second(root);
    auto& st = second.node().stocks();
    CHECK_EQ(st.PriceAt(0), expected[0]);
    CHECK_EQ(st.PriceAt(1), expected[1]);
    CHECK_EQ(st.PriceAt(2), expected[2]);

    // The RNG state is persisted too: one more tick matches a mirror that ran
    // three ticks from the same seed.
    st.AdvanceTick();
    Rig mirror;
    mirror.node().stocks().AdvanceTick();
    mirror.node().stocks().AdvanceTick();
    mirror.node().stocks().AdvanceTick();
    CHECK_EQ(st.PriceAt(0), mirror.node().stocks().PriceAt(0));
    CHECK_EQ(st.PriceAt(1), mirror.node().stocks().PriceAt(1));
    CHECK_EQ(st.PriceAt(2), mirror.node().stocks().PriceAt(2));
    std::error_code ec;
    std::filesystem::remove_all(root, ec);
}

// ---- production wiring (the seam that was missing) -------------------------

TEST(Wiring_InstallsRealPersistenceAndWallet) {
    fake::FakeKerosene kerosene;
    fake::World world;
    gta6::ports::Services base = world.services;
    // Start from the shape the game layer gives us: no persistence, no economy.
    base.persistence = nullptr;
    base.economy = nullptr;
    base.capabilities.persistence = false;
    base.capabilities.economy = false;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services services = wiring.Build(&kerosene.api, base);

    CHECK(services.persistence != nullptr);
    CHECK(services.economy != nullptr);
    CHECK(services.capabilities.persistence);
    CHECK(services.capabilities.economy);
    CHECK(services.persistence == &wiring.persistence());
    CHECK(services.economy == &wiring.wallet());
}

TEST(Wiring_RefusesWithoutADataFolder) {
    fake::FakeKerosene kerosene;
    kerosene.fail_get_data_dir = true;
    fake::World world;
    Economy economy;
    gta6::ports::Services base = world.services;
    base.economy = &economy;
    base.capabilities.economy = true;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services services = wiring.Build(&kerosene.api, base);

    CHECK(services.persistence == nullptr);
    CHECK(services.economy == nullptr);
    CHECK(!services.capabilities.persistence);
    CHECK(!services.capabilities.economy);

    bool logged = false;
    for (const std::string& line : kerosene.logs) {
        if (line.find("no data folder") != std::string::npos) logged = true;
    }
    CHECK(logged);
}

TEST(Wiring_CapabilitiesMatchPointersInBothConfigurations) {
    for (int granted = 0; granted < 2; ++granted) {
        fake::FakeKerosene kerosene;
        kerosene.fail_get_data_dir = (granted == 0);
        fake::World world;
        gta6::addon::Wiring wiring;
        const gta6::ports::Services services = wiring.Build(&kerosene.api, world.services);

        // The invariant that would have caught the original bug: the menu's
        // honest capability flag and the installed pointer must agree.
        CHECK((services.persistence != nullptr) == services.capabilities.persistence);
        CHECK((services.economy != nullptr) == services.capabilities.economy);
    }
}

// ---- model catalogue (Phase C) ---------------------------------------------

TEST(Catalog_ModelKeyMatchesThePublishedVectors) {
    // Kerosene's own published vector (src/util.cpp): the player model's key.
    // The "emerus" value was produced by an independent MurmurHash3
    // implementation, so this pins the algorithm and not one implementation.
    CHECK_EQ(gta6::data::ModelKey("player_story000_00"), 0x6B13B6B43F959856ULL);
    CHECK_EQ(gta6::data::ModelKey("emerus"), 0x9132B1FA6B156C7CULL);
    // The game hashes the lower-case name.
    CHECK_EQ(gta6::data::ModelKey("EMERUS"), gta6::data::ModelKey("emerus"));
    // An empty name must not collide with a real key.
    CHECK_EQ(gta6::data::ModelKey(""), 0ULL);
}

TEST(Catalog_ParsesPlainOverrideAndVariantRows) {
    gta6::data::ModelCatalog catalog;
    int skipped = 0;
    const int models = catalog.LoadText(
        "# comment line\n"
        "\n"
        "Super|emerus\n"
        "Sports|comet|0x0123456789ABCDEF\n"
        "Sports|comet|0x0123456789ABCDEF|name=Comet (Wrapped);presets=0x1\n"
        "Coupes & Sedans|  akane  \n"
        "no separator here\n"
        "Empty||0x1\n",
        &skipped);

    CHECK_EQ(models, 3);
    CHECK_EQ(skipped, 3);  // one variant, one line without a name, one empty name
    CHECK_EQ(catalog.Count(), 3);

    const gta6::ports::ModelEntry* emerus = catalog.Find("EMERUS");
    CHECK(emerus != nullptr);
    if (emerus != nullptr) {
        CHECK_STR(emerus->category, "Super");
        CHECK_EQ(emerus->key, gta6::data::ModelKey("emerus"));
    }

    // The third column overrides the computed key, exactly as the file's own
    // header documents.
    const gta6::ports::ModelEntry* comet = catalog.Find("comet");
    CHECK(comet != nullptr);
    if (comet != nullptr) {
        CHECK_EQ(comet->key, 0x0123456789ABCDEFULL);
        CHECK_STR(comet->category, "Sports");
    }
    CHECK_EQ(catalog.FindByKey(0x0123456789ABCDEFULL), comet);

    // Whitespace around the name is trimmed.
    const gta6::ports::ModelEntry* akane = catalog.Find("akane");
    CHECK(akane != nullptr);
    if (akane != nullptr) CHECK_STR(akane->category, "Coupes & Sedans");
}

TEST(Catalog_MissingFileLeavesItUnready) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path missing = fs::temp_directory_path(ec) / "gtavi_no_such_catalog.txt";
    CHECK(!ec);
    if (ec) return;

    gta6::data::ModelCatalog catalog;
    CHECK_EQ(catalog.LoadFile(missing.string().c_str(), nullptr), 0);
    CHECK(!catalog.Ready());
    CHECK_EQ(catalog.Count(), 0);
    CHECK(catalog.Find("emerus") == nullptr);
    CHECK(catalog.FindByKey(0x9132B1FA6B156C7CULL) == nullptr);
}

TEST(Catalog_ParseModelIdAcceptsNamesAndKeys) {
    std::uint64_t key = 0;
    CHECK(gta6::data::ParseModelId("emerus", &key));
    CHECK_EQ(key, gta6::data::ModelKey("emerus"));
    CHECK(gta6::data::ParseModelId("0x0123456789ABCDEF", &key));
    CHECK_EQ(key, 0x0123456789ABCDEFULL);
    CHECK(!gta6::data::ParseModelId("", &key));
    CHECK(!gta6::data::ParseModelId("0x", &key));
    CHECK(!gta6::data::ParseModelId("0xGG", &key));
}

TEST(Catalog_ExpectedKeyHonoursTheTablesExplicitKey) {
    // A row with a third-column key is a real variant whose key is not
    // MurmurHash3(name). Spawning uses the table's key; the post-spawn check
    // must resolve the same way or it deletes the car it just delivered.
    gta6::data::ModelCatalog catalog;
    int skipped = 0;
    CHECK_EQ(catalog.LoadText("Sports|vulture|0x0123456789ABCDEF\n", &skipped), 1);

    std::uint64_t want = 0;
    CHECK(gta6::data::ResolveExpectedKey(&catalog, "vulture", &want));
    CHECK_EQ(want, 0x0123456789ABCDEFULL);

    // Without a table the name hashes: still the right answer for a hash-only
    // table, and the one the old check always used.
    std::uint64_t hashed = 0;
    CHECK(gta6::data::ResolveExpectedKey(nullptr, "vulture", &hashed));
    CHECK_EQ(hashed, gta6::data::ModelKey("vulture"));
    CHECK(hashed != want);

    // A stored key token resolves to itself, with or without the table.
    std::uint64_t by_key = 0;
    CHECK(gta6::data::ResolveExpectedKey(&catalog, "0x0123456789ABCDEF", &by_key));
    CHECK_EQ(by_key, 0x0123456789ABCDEFULL);
}

TEST(Wiring_LoadsTheKeroseneModelTable) {
    // The real disk path: data folder mods\Kerosene\addons\<id>\, table at
    // mods\Kerosene\vehicles.txt (two levels up).
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / "gtavi_restoration_catalog_test";
    fs::remove_all(root, ec);
    ec.clear();
    const fs::path addons = root / "addons" / "com.classicgta.gtavi-restoration";
    fs::create_directories(addons, ec);
    CHECK(!ec);
    if (ec) return;
    {
        std::FILE* f = std::fopen((root / "vehicles.txt").string().c_str(), "wb");
        CHECK(f != nullptr);
        if (f != nullptr) {
            std::fputs("Super|emerus\nSports|banshee\n", f);
            std::fclose(f);
        }
    }

    fake::FakeKerosene kerosene;
    kerosene.data_dir = addons.string() + "\\";
    fake::World world;
    gta6::addon::Wiring wiring;
    const gta6::ports::Services services = wiring.Build(&kerosene.api, world.services);

    CHECK(services.catalog != nullptr);
    if (services.catalog != nullptr) {
        CHECK(services.catalog->Ready());
        CHECK_EQ(services.catalog->Count(), 2);
        CHECK(services.catalog->Find("emerus") != nullptr);
    }
    // The wallet still installs: one branch failing must not take the other
    // service down with it.
    CHECK(services.persistence != nullptr);
    CHECK(services.economy != nullptr);

    bool logged = false;
    for (const std::string& line : kerosene.logs) {
        if (line.find("2 models") != std::string::npos) logged = true;
    }
    CHECK(logged);
    fs::remove_all(root, ec);
}

TEST(Wiring_NoModelTableLeavesTheCatalogueNull) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = fs::temp_directory_path(ec) / "gtavi_restoration_catalog_missing_test";
    fs::remove_all(root, ec);
    ec.clear();
    const fs::path addons = root / "addons" / "com.classicgta.gtavi-restoration";
    fs::create_directories(addons, ec);
    CHECK(!ec);
    if (ec) return;

    fake::FakeKerosene kerosene;
    kerosene.data_dir = addons.string() + "\\";
    fake::World world;
    gta6::addon::Wiring wiring;
    const gta6::ports::Services services = wiring.Build(&kerosene.api, world.services);

    CHECK(services.catalog == nullptr);
    CHECK(services.persistence != nullptr);
    bool logged = false;
    for (const std::string& line : kerosene.logs) {
        if (line.find("no vehicle data") != std::string::npos) logged = true;
    }
    CHECK(logged);
    fs::remove_all(root, ec);
}

TEST(Catalogue_ListingsComeFromThePriceFileNotTheModelTable) {
    // The model table answers "does the game have a key"; it does not decide
    // what is for sale. With a table holding four unrelated models, the four
    // listings still come from the fixture catalogue, in file order.
    fake::FakeKerosene kerosene;
    fake::World world;
    world.catalog.Clear();
    world.catalog.LoadText(
        "Super|emerus\nSports|banshee\nMotorcycles & Bicycles|avarus\n"
        "Coupes & Sedans|akane\n");
    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));

    gta6::features::GarageLedger& garage = instance.restoration()->garage();
    CHECK_EQ(garage.ListingCount(), 4);
    const char* expected[] = {"cheetah", "sultan", "bati", "tailgater"};
    const int prices[] = {650000, 60000, 25000, 40000};
    for (int i = 0; i < 4 && i < garage.ListingCount(); ++i) {
        const gta6::features::Listing* listing = garage.ListingAt(i);
        CHECK(listing != nullptr);
        if (listing != nullptr) {
            CHECK_STR(listing->model_id, expected[i]);
            CHECK_EQ(listing->price, prices[i]);
        }
    }
}

// ---- wallet ----------------------------------------------------------------

TEST(Wallet_RoundTripsBalanceSpentAndEarned) {
    fake::Persistence store;
    gta6::features::Wallet first;
    first.SetPersistence(&store);
    first.Credit(5000, "test");
    CHECK(first.TrySpend(1200, "test"));

    gta6::features::Wallet second;
    second.SetPersistence(&store);
    CHECK(second.Load());
    CHECK_EQ(second.Balance(), 3800);
    CHECK_EQ(second.TotalSpent(), 1200);
    CHECK_EQ(second.TotalEarned(), 5000);
}

TEST(Wallet_FailedWriteRollsBackSpendAndCredit) {
    fake::Persistence store;
    store.files["wallet.dat"] = "WALLET_SCHEMA=1\nBALANCE=1000\nSPENT=0\nEARNED=1000\n";
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    CHECK(wallet.Load());

    store.fail_write = true;
    CHECK(!wallet.TrySpend(300, "test"));
    CHECK_EQ(wallet.Balance(), 1000);
    CHECK_EQ(wallet.TotalSpent(), 0);

    wallet.Credit(500, "test");
    CHECK_EQ(wallet.Balance(), 1000);
    CHECK_EQ(wallet.TotalEarned(), 1000);
}

TEST(Wallet_CorruptFileRefusesEveryOperation) {
    fake::Persistence store;
    store.files["wallet.dat"] = "WALLET_SCHEMA=1\nBALANCE=oops\nSPENT=0\nEARNED=0\n";
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    CHECK(!wallet.Load());
    CHECK(wallet.corrupt());
    CHECK(!wallet.AddFunds(10));
    CHECK(!wallet.TrySpend(1, "test"));
}

// ---- saved switches and badges ---------------------------------------------

TEST(Init_SavesAllFourSwitchValues) {
    Rig rig;
    const char* labels[] = {gta6::kerosene::labels::kMaster, gta6::kerosene::labels::kCarTheft,
                            gta6::kerosene::labels::kWanted, gta6::kerosene::labels::kArsenal};
    for (const char* label : labels) {
        const fake::ItemRecord* item = rig.kerosene.Find(label);
        CHECK(item != nullptr);
        if (item != nullptr) CHECK(item->saved);
    }
}

TEST(Init_ReplayedSwitchesWorkInEitherOrder) {
    // Kerosene replays saved values through the same callbacks. The master first:
    {
        Rig rig;
        rig.kerosene.SetToggle(gta6::kerosene::labels::kMaster, true);
        rig.kerosene.SetToggle(gta6::kerosene::labels::kCarTheft, true);
        CHECK(rig.node().car_theft().instant_unlock());
    }
    // The feature first: SetMaster re-reads the stored switch either way.
    {
        Rig rig;
        rig.kerosene.SetToggle(gta6::kerosene::labels::kCarTheft, true);
        CHECK(!rig.node().car_theft().instant_unlock());
        rig.kerosene.SetToggle(gta6::kerosene::labels::kMaster, true);
        CHECK(rig.node().car_theft().instant_unlock());
    }
}

TEST(Init_BadgesRowsTheEngineCannotSupport) {
    fake::FakeKerosene kerosene;
    fake::World world;
    world.weapon.bulk_grant = false;
    world.vehicle.supports_spawn = false;

    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));

    const fake::ItemRecord* arsenal = kerosene.Find(gta6::kerosene::labels::kArsenal);
    const fake::ItemRecord* grant = kerosene.Find(gta6::kerosene::labels::kGrantArsenal);
    const fake::ItemRecord* call = kerosene.Find(gta6::kerosene::labels::kCallVehicle);
    CHECK(arsenal != nullptr);
    CHECK(grant != nullptr);
    CHECK(call != nullptr);
    if (arsenal != nullptr) CHECK_EQ(arsenal->badge, static_cast<int32_t>(KEROSENE_BADGE_NA));
    if (grant != nullptr) CHECK_EQ(grant->badge, static_cast<int32_t>(KEROSENE_BADGE_NA));
    if (call != nullptr) CHECK_EQ(call->badge, static_cast<int32_t>(KEROSENE_BADGE_NA));
}

TEST(Init_LeavesSupportedRowsUnbadged) {
    Rig rig;  // weapon and vehicle both report support
    const fake::ItemRecord* arsenal = rig.kerosene.Find(gta6::kerosene::labels::kArsenal);
    const fake::ItemRecord* grant = rig.kerosene.Find(gta6::kerosene::labels::kGrantArsenal);
    const fake::ItemRecord* call = rig.kerosene.Find(gta6::kerosene::labels::kCallVehicle);
    CHECK(arsenal != nullptr);
    CHECK(grant != nullptr);
    CHECK(call != nullptr);
    if (arsenal != nullptr) CHECK_EQ(arsenal->badge, static_cast<int32_t>(KEROSENE_BADGE_NONE));
    if (grant != nullptr) CHECK_EQ(grant->badge, static_cast<int32_t>(KEROSENE_BADGE_NONE));
    if (call != nullptr) CHECK_EQ(call->badge, static_cast<int32_t>(KEROSENE_BADGE_NONE));
}

TEST(Init_BadgesDeliveryWithoutData) {
    // The engine can spawn, but there is no key table, so the row is still
    // not usable. Badging only on the engine half would leave a live-looking
    // row that every press fails.
    NoDataRig rig;
    const fake::ItemRecord* call = rig.kerosene.Find(gta6::kerosene::labels::kCallVehicle);
    CHECK(call != nullptr);
    if (call != nullptr) CHECK_EQ(call->badge, static_cast<int32_t>(KEROSENE_BADGE_NA));
}

TEST(Init_BuyVehicleSaysDeliveryIsUnavailable) {
    // No model table: the priced listings still appear, and the description
    // names the half that is missing instead of letting every press fail.
    fake::FakeKerosene kerosene;
    fake::World world;
    world.catalog.Clear();
    gta6::addon::Instance instance;
    CHECK_EQ(instance.Init(&kerosene.api, world.services), static_cast<int32_t>(KEROSENE_OK));

    const fake::ItemRecord* item = kerosene.Find(gta6::kerosene::labels::kBuyVehicle);
    CHECK(item != nullptr);
    if (item != nullptr) {
        CHECK(item->kind == fake::ItemKind::List);
        CHECK(item->description.find("vehicles.txt was not found") != std::string::npos);
    }
    for (const fake::ItemRecord& rec : kerosene.items) {
        if (ContainsHostBrand(rec.label) || ContainsHostBrand(rec.description)) {
            const std::string where = "page item names the host brand: " + rec.label;
            Fail(__FILE__, __LINE__, "Init_BuyVehicleSaysDeliveryIsUnavailable", where.c_str());
        }
    }
}

TEST(Init_BuyVehicleNamesTheCatalogueAsItsSource) {
    Rig rig;
    const fake::ItemRecord* item = rig.kerosene.Find(gta6::kerosene::labels::kBuyVehicle);
    CHECK(item != nullptr);
    if (item != nullptr) {
        CHECK(item->description.find("data/leonida/catalogue.csv") != std::string::npos);
        CHECK(item->description.find("unknown model is refused") != std::string::npos);
    }
}

// ---- production wiring -----------------------------------------------------
// Probes, run 2026-12-14, both green BEFORE these tests existed and now red:
//   (a) deleting the three `base.* = nullptr` lines in Wiring::Build's refusal
//       branch -> Wiring_RefusedRebuildDoesNotLeaveStalePointers (3 failures);
//   (b) replacing `wallet_.Load()` with `false` ->
//       Wiring_InstallsRealObjectsAndLoadsWalletFromDisk (balance 0, wanted 61000).
// The first test's base is already empty, so it alone would not have caught (a);
// the rebuild test is the one that reaches the detach code.

TEST(Wiring_RefusesFolderDetachesEveryService) {
    fake::FakeKerosene kerosene;
    kerosene.fail_get_data_dir = true;
    fake::World world;
    world.services.economy = nullptr;
    world.services.persistence = nullptr;
    world.services.catalog = nullptr;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services built = wiring.Build(&kerosene.api, world.services);

    CHECK(built.persistence == nullptr);
    CHECK(built.economy == nullptr);
    CHECK(built.catalog == nullptr);
    CHECK(!built.capabilities.persistence);
    CHECK(!built.capabilities.economy);
}

TEST(Wiring_InstallsRealObjectsAndLoadsWalletFromDisk) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("wiring_real");
    const std::string dir = PrepareDataDir(root);
    WriteFixtureFile(dir + "wallet.dat",
                     "WALLET_SCHEMA=1\nBALANCE=61000\nSPENT=30000\nEARNED=100000\n");

    fake::FakeKerosene kerosene;
    kerosene.data_dir = dir;
    fake::World world;
    world.services.economy = nullptr;
    world.services.persistence = nullptr;
    world.services.catalog = nullptr;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services built = wiring.Build(&kerosene.api, world.services);

    // The real objects, not the fake the logic rig injects.
    CHECK(built.persistence == &wiring.persistence());
    CHECK(built.economy == &wiring.wallet());
    CHECK_EQ(wiring.wallet().Balance(), 61000);
    CHECK(built.catalog == &wiring.catalog());
    CHECK(wiring.catalog().Ready());
    CHECK(built.capabilities.persistence);
    CHECK(built.capabilities.economy);

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Wiring_RefusedRebuildDoesNotLeaveStalePointers) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("wiring_stale");
    const std::string dir = PrepareDataDir(root);

    fake::FakeKerosene kerosene;
    kerosene.data_dir = dir;
    fake::World world;
    world.services.economy = nullptr;
    world.services.persistence = nullptr;
    world.services.catalog = nullptr;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services first = wiring.Build(&kerosene.api, world.services);
    CHECK(first.economy != nullptr);
    CHECK(first.persistence != nullptr);

    // Kerosene can refuse on a re-init where it granted before. Feeding the
    // previous result back is that case: the refusal must detach it.
    kerosene.fail_get_data_dir = true;
    const gta6::ports::Services second = wiring.Build(&kerosene.api, first);
    CHECK(second.persistence == nullptr);
    CHECK(second.economy == nullptr);
    CHECK(second.catalog == nullptr);
    CHECK(!second.capabilities.persistence);
    CHECK(!second.capabilities.economy);

    std::error_code ec;
    fs::remove_all(root, ec);
}

// ---- persistence backup ----------------------------------------------------

TEST(Persistence_ReportsTooLargeInsteadOfAParsedPrefix) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("persistence_large");
    std::error_code ec;
    fs::create_directories(root, ec);
    CHECK(!ec);

    gta6::kerosene::FilePersistence store;
    const std::string prefix = root + "\\";
    store.SetDataDir(prefix.c_str());

    const std::string big(100, 'A');
    CHECK(store.Write("garage.dat", big.data(), big.size()));

    char out[32] = {};
    std::size_t read = 0;
    bool from_backup = false;
    CHECK_EQ(store.Read("garage.dat", out, sizeof out, &read, &from_backup),
             gta6::ports::ReadStatus::TooLarge);
    CHECK_EQ(read, static_cast<std::size_t>(0));

    // A file that exactly fits is still readable: the guard must not fire on
    // the boundary it is supposed to allow.
    const std::string exact(32, 'B');
    CHECK(store.Write("garage.dat", exact.data(), exact.size()));
    CHECK_EQ(store.Read("garage.dat", out, sizeof out, &read, &from_backup),
             gta6::ports::ReadStatus::Ok);
    CHECK_EQ(read, static_cast<std::size_t>(32));

    fs::remove_all(root, ec);
}

TEST(Persistence_ReadFallsBackToTheBackup) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path dir = fs::temp_directory_path(ec) / "gtavi_restoration_bak_test";
    CHECK(!ec);
    if (ec) return;
    fs::remove_all(dir, ec);
    ec.clear();
    fs::create_directories(dir, ec);
    CHECK(!ec);
    if (ec) return;

    gta6::kerosene::FilePersistence store;
    const std::string prefix = dir.string() + "\\";
    store.SetDataDir(prefix.c_str());

    CHECK(store.Write("wallet.dat", "first", 5));
    CHECK(store.Write("wallet.dat", "second", 6));
    CHECK(fs::exists(dir / "wallet.dat.bak"));

    // Missing primary: the backup is the previous good state.
    CHECK(fs::remove(dir / "wallet.dat", ec));
    CHECK(!ec);
    char out[32] = {};
    std::size_t read = 0;
    bool from_backup = false;
    CHECK_EQ(store.Read("wallet.dat", out, sizeof out, &read, &from_backup),
             gta6::ports::ReadStatus::Ok);
    CHECK(from_backup);
    CHECK_EQ(read, static_cast<std::size_t>(5));
    CHECK_STR(std::string(out, read), "first");

    // Zero-byte primary: the shape a crash-truncated write leaves.
    std::FILE* truncated = std::fopen((dir / "wallet.dat").string().c_str(), "wb");
    CHECK(truncated != nullptr);
    if (truncated != nullptr) std::fclose(truncated);
    std::memset(out, 0, sizeof out);
    read = 0;
    from_backup = false;
    CHECK_EQ(store.Read("wallet.dat", out, sizeof out, &read, &from_backup),
             gta6::ports::ReadStatus::Ok);
    CHECK(from_backup);
    CHECK_EQ(read, static_cast<std::size_t>(5));
    CHECK_STR(std::string(out, read), "first");

    fs::remove_all(dir, ec);
}

// ---- money messages --------------------------------------------------------

TEST(Money_BuyGarageWithUnwritableWalletIsNotInsufficientFunds) {
    Rig rig;
    rig.economy.cash = 1000000;
    rig.economy.fail_spend = true;

    const auto result = rig.node().garage().TryBuyGarage("garage.port_gellhorn");
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(std::strstr(result.message, "could not be saved") != nullptr);
}

TEST(Money_BuyVehicleWithUnwritableWalletIsNotInsufficientFunds) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());

    rig.economy.fail_spend = true;
    const auto result = rig.node().garage().TryBuyVehicle("sultan");
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(std::strstr(result.message, "could not be saved") != nullptr);
}

TEST(Money_ClaimWithUnwritableWalletIsNotInsufficientFunds) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
    rig.world.vehicle.alive = false;
    rig.node().garage().SlowTick(1000);
    CHECK_EQ(rig.node().garage().DestroyedCount(), 1);

    rig.economy.fail_spend = true;
    const auto result = rig.node().garage().TryPayInsuranceClaim();
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(std::strstr(result.message, "could not be saved") != nullptr);
}

TEST(Money_BlackjackDealWithUnwritableWalletIsNotInsufficientFunds) {
    Rig rig;
    rig.economy.cash = 1000;
    rig.economy.fail_spend = true;

    auto& blackjack = rig.node().blackjack();
    CHECK(!blackjack.Deal(100));
    CHECK(std::strstr(blackjack.last_message(), "could not be saved") != nullptr);
}

TEST(Money_BlackjackDoubleWithUnwritableWalletIsNotInsufficientFunds) {
    Rig rig;
    rig.economy.cash = 1000;
    auto& blackjack = rig.node().blackjack();
    blackjack.ForceNextCard(2, gta6::features::Suit::Spades);
    blackjack.ForceNextCard(6, gta6::features::Suit::Clubs);
    blackjack.ForceNextCard(3, gta6::features::Suit::Hearts);
    blackjack.ForceNextCard(5, gta6::features::Suit::Diamonds);
    CHECK(blackjack.Deal(100));

    rig.economy.fail_spend = true;
    CHECK(!blackjack.DoubleDown());
    CHECK(std::strstr(blackjack.last_message(), "could not be saved") != nullptr);
}

TEST(Money_StockBuyWithUnwritableWalletIsNotInsufficientFunds) {
    Rig rig;
    auto& stocks = rig.node().stocks();
    rig.economy.cash = 10000;
    rig.economy.fail_spend = true;

    const auto result = stocks.Buy(stocks.SymbolAt(0), 10);
    CHECK_EQ(result.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK(std::strstr(result.message, "could not be saved") != nullptr);

    // Negative control: a genuinely short balance still reads as funds.
    rig.economy.fail_spend = false;
    rig.economy.cash = 0;
    CHECK_EQ(stocks.Buy(stocks.SymbolAt(0), 10).status,
             gta6::features::StockStatus::InsufficientFunds);
}

TEST(Money_BribeWithUnwritableWalletIsNotInsufficientFunds) {
    Rig rig;
    rig.world.player.wanted = 2;
    rig.economy.cash = 5000;
    rig.economy.fail_spend = true;

    auto& wanted = rig.node().wanted();
    CHECK(!wanted.TryPayNSprayBribe());
    CHECK(std::strstr(wanted.last_message(), "could not be saved") != nullptr);
}

TEST(Wallet_LifetimeTotalsNeverOutgrowTheParserCeiling) {
    // A long-lived wallet whose balance stays under the ceiling can still earn
    // or spend more than 100,000,000 over many transactions. The writer must
    // never produce a file the parser rejects on the next launch.
    fake::Persistence store;
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    for (int i = 0; i < 10; ++i) CHECK(wallet.Credit(10000000, "cycle") ==
                                       gta6::ports::CreditResult::Credited);
    CHECK_EQ(wallet.Balance(), 100000000);
    CHECK(wallet.TrySpend(1, "cycle"));
    CHECK_EQ(wallet.Balance(), 99999999);
    CHECK(wallet.Credit(1, "cycle") == gta6::ports::CreditResult::Credited);

    gta6::features::Wallet reloaded;
    reloaded.SetPersistence(&store);
    CHECK(reloaded.Load());
    CHECK_EQ(reloaded.Balance(), 100000000);
    CHECK(reloaded.TotalEarned() <= gta6::ports::IEconomyService::kMaxBalance);
    CHECK(reloaded.TotalSpent() <= gta6::ports::IEconomyService::kMaxBalance);

    // Same invariant through the spend counter, which can also exceed the
    // ceiling while the live balance is zero.
    fake::Persistence spend_store;
    gta6::features::Wallet spender;
    spender.SetPersistence(&spend_store);
    CHECK(spender.SetBalance(100000000));
    CHECK(spender.TrySpend(100000000, "cycle"));
    CHECK(spender.SetBalance(100000000));
    CHECK(spender.TrySpend(100000000, "cycle"));

    gta6::features::Wallet spend_reloaded;
    spend_reloaded.SetPersistence(&spend_store);
    CHECK(spend_reloaded.Load());
    CHECK_EQ(spend_reloaded.Balance(), 0);
    CHECK(spend_reloaded.TotalSpent() <= gta6::ports::IEconomyService::kMaxBalance);
}

TEST(Stocks_SellCreditFailureKeepsSharesAndSaysSo) {
    Rig rig;
    rig.economy.cash = 10000;
    auto& st = rig.node().stocks();
    const int price = st.PriceAt(0);
    CHECK(st.Buy(st.SymbolAt(0), 10).ok());
    rig.economy.fail_credit = true;

    const auto sell = st.Sell(st.SymbolAt(0), 10);
    CHECK_EQ(sell.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK(std::strstr(sell.message, "could not") != nullptr);
    CHECK_EQ(st.HoldingsAt(0), 10);
    CHECK_EQ(rig.economy.cash, 10000 - price * 10);

    rig.economy.fail_credit = false;
    const auto retry = st.Sell(st.SymbolAt(0), 10);
    CHECK(retry.ok());
    CHECK_EQ(st.HoldingsAt(0), 0);
    CHECK_EQ(rig.economy.cash, 10000);
}

TEST(Blackjack_CreditFailureKeepsHandUnsettledAndCanRetry) {
    Rig rig;
    rig.economy.cash = 1000;
    auto& bj = rig.node().blackjack();
    bj.ForceNextCard(1, gta6::features::Suit::Spades);
    bj.ForceNextCard(10, gta6::features::Suit::Clubs);
    bj.ForceNextCard(13, gta6::features::Suit::Hearts);
    bj.ForceNextCard(9, gta6::features::Suit::Diamonds);
    rig.economy.fail_credit = true;

    CHECK(bj.Deal(100));
    CHECK_EQ(rig.economy.cash, 900);  // stake still held, no false win
    CHECK_EQ(bj.outcome(), gta6::features::Outcome::None);
    CHECK(bj.status() != gta6::features::HandStatus::Settled);
    CHECK(std::strstr(bj.last_message(), "could not") != nullptr);

    rig.economy.fail_credit = false;
    CHECK(bj.Stand());
    CHECK_EQ(bj.outcome(), gta6::features::Outcome::PlayerBlackjack);
    CHECK_EQ(rig.economy.cash, 1150);
}

TEST(Intent_RefundCleanupFailureMarksTerminalAndNeverMints) {
    LedgerRig rig;
    CHECK(rig.wallet.TrySpend(30000, "BuyGarage"));
    rig.store.files[gta6::features::GarageLedger::kIntentFileName] =
        "PURCHASE_SCHEMA=1\nSTATE=DEBITED\nOP=GARAGE\nITEM=garage.port_gellhorn\n"
        "GARAGE=\nSLOT=-1\nPRICE=30000\n";
    rig.store.fail_remove = true;

    auto first = rig.MakeLedger();
    CHECK_EQ(first->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    const auto intent = rig.store.files.find(gta6::features::GarageLedger::kIntentFileName);
    CHECK(intent != rig.store.files.end());
    if (intent != rig.store.files.end()) {
        CHECK(intent->second.find("STATE=REFUNDED") != std::string::npos);
    }

    // A second launch must not refund the same DEBITED record again.
    auto second = rig.MakeLedger();
    CHECK_EQ(second->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);

    rig.store.fail_remove = false;
    auto third = rig.MakeLedger();
    CHECK_EQ(third->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) ==
          rig.store.files.end());
}

TEST(Garage_FailedSaveRefundCleanupFailureMarksTerminalAndNeverMints) {
    LedgerRig rig;
    rig.store.fail_write_name = gta6::features::GarageLedger::kFileName;
    rig.store.fail_remove = true;

    const auto result = rig.garage->TryBuyGarage("garage.port_gellhorn");
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    const auto intent = rig.store.files.find(gta6::features::GarageLedger::kIntentFileName);
    CHECK(intent != rig.store.files.end());
    if (intent != rig.store.files.end()) {
        CHECK(intent->second.find("STATE=REFUNDED") != std::string::npos);
    }

    rig.store.fail_write_name.clear();
    rig.store.fail_remove = false;
    auto next = rig.MakeLedger();
    CHECK_EQ(next->LoadState(), gta6::features::LoadOutcome::Fresh);
    CHECK_EQ(rig.wallet.Balance(), 1000000);
    CHECK(rig.store.files.find(gta6::features::GarageLedger::kIntentFileName) ==
          rig.store.files.end());
}

TEST(Money_ClaimRefundFailureBlocksFurtherBuying) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
    rig.world.vehicle.alive = false;
    rig.node().garage().SlowTick(1000);
    CHECK_EQ(rig.node().garage().DestroyedCount(), 1);

    rig.world.persistence.fail_write_name = gta6::features::GarageLedger::kFileName;
    rig.economy.fail_refund = true;
    const auto result = rig.node().garage().TryPayInsuranceClaim();
    CHECK_EQ(result.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(rig.node().garage().PurchasesBlocked());

    rig.world.persistence.fail_write_name.clear();
    rig.economy.fail_refund = false;
    const auto blocked = rig.node().garage().TryBuyGarage("garage.grassrivers");
    CHECK_EQ(blocked.status, gta6::features::OpStatus::PersistenceFailed);
    CHECK(std::strstr(blocked.message, "blocked") != nullptr);
}

TEST(Shutdown_UnsubscribesEventsAndResetsHandles) {
    Rig rig;
    CHECK_EQ(rig.kerosene.ActiveSubscriptions(), 3);
    rig.instance.Shutdown();
    CHECK_EQ(rig.kerosene.ActiveSubscriptions(), 0);
    CHECK_EQ(rig.world.vehicle.reset_handles_calls, 1);
}

TEST(Init_ReinitWithoutShutdownUnsubscribesOldEventsFirst) {
    Rig rig;
    CHECK_EQ(rig.kerosene.ActiveSubscriptions(), 3);
    CHECK_EQ(rig.instance.Init(&rig.kerosene.api, rig.world.services),
             static_cast<int32_t>(KEROSENE_OK));
    CHECK_EQ(rig.kerosene.ActiveSubscriptions(), 3);
    CHECK_EQ(rig.kerosene.subscriptions.size(), static_cast<size_t>(6));
}

TEST(Wiring_ReinitReloadsModelTableInsteadOfSeeingDuplicates) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("wiring_reload_catalog");
    const std::string dir = PrepareDataDir(root);

    fake::FakeKerosene kerosene;
    kerosene.data_dir = dir;
    fake::World world;
    world.services.economy = nullptr;
    world.services.persistence = nullptr;
    world.services.catalog = nullptr;

    gta6::addon::Wiring wiring;
    const gta6::ports::Services first = wiring.Build(&kerosene.api, world.services);
    CHECK(first.catalog != nullptr);
    CHECK_EQ(wiring.catalog().Count(), 4);

    const gta6::ports::Services second = wiring.Build(&kerosene.api, first);
    CHECK(second.catalog != nullptr);
    CHECK(wiring.catalog().Ready());
    CHECK_EQ(wiring.catalog().Count(), 4);

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST(Garage_StoreRefusesARecycledHandleWithoutTouchingTheEntity) {
    Rig rig;
    rig.economy.cash = 1000000;
    CHECK(rig.node().garage().TryBuyGarage("garage.port_gellhorn").ok());
    CHECK(rig.node().garage().TryBuyVehicle("sultan").ok());
    CHECK(rig.node().garage().TryCallPersonalVehicle().ok());
    rig.world.vehicle.alive = true;
    rig.world.vehicle.alive_model_matches = false;  // handle now names another car
    rig.world.vehicle.position_calls = 0;

    const auto result = rig.node().garage().TryStoreActiveVehicle();
    CHECK(!result.ok());
    CHECK(std::strstr(result.message, "no longer") != nullptr);
    CHECK_EQ(rig.world.vehicle.position_calls, 0);
    CHECK_EQ(rig.world.vehicle.mark_calls, 0);
    CHECK_EQ(rig.world.vehicle.delete_calls, 0);
    CHECK_EQ(rig.world.vehicle.release_slot_calls, 1);
    CHECK(rig.node().garage().HasActiveOut());
}

TEST(HandleTable_ReleaseAllClearsEverySlot) {
    struct Entity {
        std::uintptr_t value = 0;
        bool valid() const { return value != 0; }
        bool operator==(const Entity& other) const { return value == other.value; }
    };
    gta6::game::HandleTable<Entity, 4> table;
    CHECK(table.Allocate(Entity{1}) > 0);
    CHECK(table.Allocate(Entity{2}) > 0);
    CHECK_EQ(table.Used(), 2);
    table.ReleaseAll();
    CHECK_EQ(table.Used(), 0);
    CHECK_EQ(table.FromId(1).value, 0u);
    CHECK(table.Allocate(Entity{3}) > 0);
    CHECK_EQ(table.Used(), 1);
}

TEST(Wanted_AdapterWiresSetMaxWantedLevel) {
    const std::string path =
        std::string(GTAVI_SOURCE_DIR) + "\\src\\game\\vicehook_game.cpp";
    const std::string src = ReadWholeFile(path);
    CHECK(!src.empty());
    const std::size_t fn = src.find("void SetMaxWantedLevel(int");
    const std::size_t next = src.find("bool ArePoliceSpottingPlayer", fn);
    CHECK(fn != std::string::npos);
    CHECK(next != std::string::npos);
    if (fn == std::string::npos || next == std::string::npos) return;
    const std::string body = src.substr(fn, next - fn);
    CHECK(body.find("PLAYER::SET_MAX_WANTED_LEVEL(max_level)") != std::string::npos);
    CHECK(body.find("unsupported") == std::string::npos);
}

TEST(Catalog_LoadTextReplacesPriorEntries) {
    gta6::data::ModelCatalog catalog;
    CHECK_EQ(catalog.LoadText("Sports|alpha\n"), 1);
    CHECK_EQ(catalog.Count(), 1);
    CHECK_EQ(catalog.LoadText("Sports|beta\n"), 1);
    CHECK_EQ(catalog.Count(), 1);
    CHECK(catalog.Find("alpha") == nullptr);
    CHECK(catalog.Find("beta") != nullptr);
}

TEST(Catalog_MissingFileClearsPriorEntries) {
    gta6::data::ModelCatalog catalog;
    CHECK_EQ(catalog.LoadText("Sports|alpha\n"), 1);
    CHECK_EQ(catalog.LoadFile("Z:\\no-such-folder\\vehicles.txt"), 0);
    CHECK(!catalog.Ready());
    CHECK_EQ(catalog.Count(), 0);
}

TEST(Catalog_LongLineIsRejectedNotTruncated) {
    gta6::data::ModelCatalog catalog;
    int skipped = 0;
    const std::string line =
        "Sports|sultan|0x0123456789ABCDEF|" + std::string(300, 'x') + "\n";
    CHECK_EQ(catalog.LoadText(line.c_str(), &skipped), 0);
    CHECK_EQ(skipped, 1);
    CHECK(catalog.Find("sultan") == nullptr);
}

TEST(Catalog_CategoryLongerThanFieldIsRejected) {
    gta6::data::ModelCatalog catalog;
    int skipped = 0;
    const std::string line = std::string(24, 'a') + "|sultan\n";
    CHECK_EQ(catalog.LoadText(line.c_str(), &skipped), 0);
    CHECK_EQ(skipped, 1);
    CHECK(catalog.Find("sultan") == nullptr);
}

TEST(Catalog_OversizedFileIsRejected) {
    namespace fs = std::filesystem;
    const std::string root = FreshScratch("catalog_too_big");
    std::error_code ec;
    fs::create_directories(root, ec);
    const std::string path = root + "\\vehicles.txt";
    {
        std::ofstream out(path, std::ios::binary);
        const std::string line = "Sports|sultan\n";
        while (out.tellp() < 600 * 1024) out.write(line.data(), line.size());
    }
    gta6::data::ModelCatalog catalog;
    CHECK_EQ(catalog.LoadFile(path.c_str()), 0);
    CHECK(!catalog.Ready());
    fs::remove_all(root, ec);
}

TEST(Garage_ModelTokenLongerThanStoredFieldIsRejected) {
    Rig rig;
    gta6::features::GarageLedger ledger(rig.world.services);
    const std::string too_long(60, 'a');
    CHECK(!ledger.RegisterVehicleModel(too_long.c_str(), "Long Name", 100,
                                       gta6::features::Category::Standard));
}

TEST(Host_ReadHostInfoValidatesPinnedBuild) {
    CHECK(gta6::game::IsSupportedGameBuild(gta6::game::kPinnedGameBuild));
    CHECK(!gta6::game::IsSupportedGameBuild(gta6::game::kPinnedGameBuild + 1));
    const std::string header = ReadWholeFile(std::string(GTAVI_SOURCE_DIR) +
                                             "\\src\\game\\vicehook_game.h");
    const std::string src = ReadWholeFile(std::string(GTAVI_SOURCE_DIR) +
                                          "\\src\\game\\vicehook_game.cpp");
    CHECK(header.find("kPinnedGameBuild") != std::string::npos);
    CHECK(src.find("g_host.hook_version != 0 && IsSupportedGameBuild(g_host.game_build)") !=
          std::string::npos);
    CHECK(src.find("unsupported game build") != std::string::npos);
}

TEST(NativeInvokeGuardsMissingNativeAndNullResult) {
    const std::string src = ReadWholeFile(std::string(GTAVI_SOURCE_DIR) +
                                          "\\third_party\\vicehook\\inc\\nativecaller.h");
    CHECK(!src.empty());
    CHECK(src.find("nativeExists(id)") != std::string::npos);
    CHECK(src.find("ret == nullptr") != std::string::npos);
}

TEST(InitBuffersAreHeapAllocatedNotOnTheFiberStack) {
    const char* files[] = {"\\src\\data\\model_catalog.cpp", "\\src\\data\\leonida_data.cpp",
                           "\\src\\data\\vehicle_catalogue.cpp"};
    for (const char* relative : files) {
        const std::string src = ReadWholeFile(std::string(GTAVI_SOURCE_DIR) + relative);
        CHECK(!src.empty());
        CHECK(src.find("char buffer[kMaxFileBytes") == std::string::npos);
        CHECK(src.find("std::unique_ptr<char[]>") != std::string::npos);
    }
}

// ---- audit findings 2026-12-16 ----------------------------------------------

TEST(Stocks_OverflowingOrderIsRejectedBeforeWalletUse) {
    std::map<std::string, std::string> files;
    files["stocks.dat"] =
        "STOCKS_SCHEMA=1\nRNG=4242\nSPENT=0\nREALISED=0\nTICKERS=3\n"
        "TICKER=LCN1|99614720|0\nTICKER=LCN2|75|0\nTICKER=BETA|240|0\n";
    StoredRig rig(files);
    rig.economy.cash = 100000000;
    auto& st = rig.node().stocks();
    const auto buy = st.Buy("LCN1", 8192);
    CHECK_EQ(buy.status, gta6::features::StockStatus::InsufficientFunds);
    CHECK_EQ(st.HoldingsAt(0), 0);
    CHECK_EQ(rig.economy.cash, 100000000);
    CHECK_EQ(rig.economy.spend_calls, 0);
}

TEST(Stocks_HugeQuantityIsRejectedAsBadQuantity) {
    Rig rig;
    rig.economy.cash = 10000;
    auto& st = rig.node().stocks();
    CHECK_EQ(st.Buy(st.SymbolAt(0), 10).status, gta6::features::StockStatus::Succeeded);
    const int held = st.HoldingsAt(0);
    const int cash = rig.economy.cash;
    const auto buy = st.Buy(st.SymbolAt(0), 2147483647);
    CHECK_EQ(buy.status, gta6::features::StockStatus::BadQuantity);
    CHECK_EQ(st.HoldingsAt(0), held);
    CHECK_EQ(rig.economy.cash, cash);
}

TEST(Stocks_PortfolioValueSaturatesInsteadOfOverflowing) {
    std::map<std::string, std::string> files;
    files["stocks.dat"] =
        "STOCKS_SCHEMA=1\nRNG=4242\nSPENT=0\nREALISED=0\nTICKERS=3\n"
        "TICKER=LCN1|100000000|9999\nTICKER=LCN2|75|0\nTICKER=BETA|240|0\n";
    StoredRig rig(files);
    CHECK_EQ(rig.node().stocks().PortfolioValue(),
             gta6::ports::IEconomyService::kMaxBalance);
}

TEST(Stocks_ZeroRngInFileIsRejectedAsCorrupt) {
    std::map<std::string, std::string> files;
    files["stocks.dat"] =
        "STOCKS_SCHEMA=1\nRNG=0\nSPENT=0\nREALISED=0\nTICKERS=3\n"
        "TICKER=LCN1|120|0\nTICKER=LCN2|75|0\nTICKER=BETA|240|0\n";
    StoredRig rig(files);
    CHECK(rig.node().stocks().corrupt());
}

TEST(Stocks_SellWriteFailureKeepsWalletLifetimeTotalsExact) {
    fake::Persistence store;
    gta6::features::Wallet wallet;
    wallet.SetPersistence(&store);
    CHECK(wallet.Credit(10000, "seed") == gta6::ports::CreditResult::Credited);
    gta6::ports::Services services;
    services.economy = &wallet;
    services.persistence = &store;
    gta6::features::Stocks stocks(services);
    stocks.SetPersistence(&store);
    CHECK(stocks.RegisterTicker("LCN1", "Liberty City National", 120));

    store.fail_write_name = gta6::features::Stocks::kFileName;
    const auto failed_buy = stocks.Buy("LCN1", 10);
    CHECK_EQ(failed_buy.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK_EQ(wallet.Balance(), 10000);
    CHECK_EQ(wallet.TotalSpent(), 0);
    CHECK_EQ(wallet.TotalEarned(), 10000);

    store.fail_write_name.clear();
    CHECK_EQ(stocks.Buy("LCN1", 10).status, gta6::features::StockStatus::Succeeded);
    CHECK_EQ(wallet.Balance(), 8800);
    CHECK_EQ(wallet.TotalSpent(), 1200);
    CHECK_EQ(wallet.TotalEarned(), 10000);

    store.fail_write_name = gta6::features::Stocks::kFileName;
    const auto failed_sell = stocks.Sell("LCN1", 10);
    CHECK_EQ(failed_sell.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK_EQ(stocks.HoldingsAt(0), 10);
    CHECK_EQ(wallet.Balance(), 8800);
    CHECK_EQ(wallet.TotalSpent(), 1200);
    CHECK_EQ(wallet.TotalEarned(), 10000);

    gta6::features::Wallet reloaded;
    reloaded.SetPersistence(&store);
    CHECK(reloaded.Load());
    CHECK_EQ(reloaded.Balance(), 8800);
    CHECK_EQ(reloaded.TotalSpent(), 1200);
    CHECK_EQ(reloaded.TotalEarned(), 10000);
}

TEST(Stocks_SellRefusalFromWalletNamesTheRealReason) {
    Rig rig;
    rig.economy.cash = 10000;
    auto& st = rig.node().stocks();
    CHECK_EQ(st.Buy(st.SymbolAt(0), 10).status, gta6::features::StockStatus::Succeeded);
    rig.economy.credit_refused = true;
    const auto sell = st.Sell(st.SymbolAt(0), 10);
    CHECK_EQ(sell.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK(std::strstr(sell.message, "refused") != nullptr);
    CHECK_EQ(st.HoldingsAt(0), 10);
}

TEST(Stocks_ReplayRefundsADebitedBuyIntent) {
    std::map<std::string, std::string> files;
    files["stock_trade.dat"] =
        "STOCK_INTENT_SCHEMA=1\nSTATE=DEBITED\nOP=BUY\nSYMBOL=LCN1\nQTY=10\nAMOUNT=1200\n"
        "AFTER_HOLDINGS=10\nAFTER_SPENT=1200\nAFTER_REALISED=0\n";
    StoredRig rig(files, 8800);
    CHECK_EQ(rig.economy.cash, 10000);
    CHECK_EQ(rig.economy.refund_calls, 1);
    CHECK(rig.world.persistence.files.find("stock_trade.dat") ==
          rig.world.persistence.files.end());
    CHECK_EQ(rig.node().stocks().HoldingsAt(0), 0);
}

TEST(Stocks_ReplayReversesACreditedSellIntent) {
    std::map<std::string, std::string> files;
    files["stocks.dat"] =
        "STOCKS_SCHEMA=1\nRNG=4242\nSPENT=1200\nREALISED=0\nTICKERS=3\n"
        "TICKER=LCN1|120|10\nTICKER=LCN2|75|0\nTICKER=BETA|240|0\n";
    files["stock_trade.dat"] =
        "STOCK_INTENT_SCHEMA=1\nSTATE=CREDITED\nOP=SELL\nSYMBOL=LCN1\nQTY=10\nAMOUNT=1200\n"
        "AFTER_HOLDINGS=0\nAFTER_SPENT=1200\nAFTER_REALISED=1200\n";
    StoredRig rig(files, 10000);
    CHECK_EQ(rig.economy.cash, 8800);
    CHECK_EQ(rig.economy.reverse_credit_calls, 1);
    CHECK(rig.world.persistence.files.find("stock_trade.dat") ==
          rig.world.persistence.files.end());
    CHECK_EQ(rig.node().stocks().HoldingsAt(0), 10);
}

TEST(Stocks_ReplayClearsACompletedIntentWithoutUndoing) {
    std::map<std::string, std::string> files;
    files["stocks.dat"] =
        "STOCKS_SCHEMA=1\nRNG=4242\nSPENT=1200\nREALISED=0\nTICKERS=3\n"
        "TICKER=LCN1|120|10\nTICKER=LCN2|75|0\nTICKER=BETA|240|0\n";
    files["stock_trade.dat"] =
        "STOCK_INTENT_SCHEMA=1\nSTATE=DEBITED\nOP=BUY\nSYMBOL=LCN1\nQTY=10\nAMOUNT=1200\n"
        "AFTER_HOLDINGS=10\nAFTER_SPENT=1200\nAFTER_REALISED=0\n";
    StoredRig rig(files, 8800);
    CHECK_EQ(rig.economy.cash, 8800);
    CHECK_EQ(rig.economy.refund_calls, 0);
    CHECK(rig.world.persistence.files.find("stock_trade.dat") ==
          rig.world.persistence.files.end());
}

TEST(Stocks_BlockTradingWhenRollbackCannotBePersisted) {
    Rig rig;
    rig.economy.cash = 10000;
    rig.world.persistence.fail_write_name = "stocks.dat";
    rig.economy.fail_refund = true;
    auto& st = rig.node().stocks();
    const auto failed = st.Buy(st.SymbolAt(0), 10);
    CHECK_EQ(failed.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK_EQ(st.HoldingsAt(0), 0);

    rig.world.persistence.fail_write_name.clear();
    rig.economy.fail_refund = false;
    const auto blocked = st.Buy(st.SymbolAt(0), 10);
    CHECK_EQ(blocked.status, gta6::features::StockStatus::PersistenceFailed);
    CHECK(std::strstr(blocked.message, "blocked") != nullptr);
    CHECK_EQ(st.HoldingsAt(0), 0);
}

// ---- entry point -----------------------------------------------------------
int main() {
    int failed_tests = 0;
    const int total = static_cast<int>(Registry().size());

    for (const TestCase& test : Registry()) {
        g_current_test = test.name;
        g_failures.clear();
        test.fn();
        if (!g_failures.empty()) {
            ++failed_tests;
            std::printf("FAIL %s\n", test.name);
            for (const std::string& line : g_failures) std::printf("%s\n", line.c_str());
        }
    }

    std::printf("\n%d/%d tests passed (%d checks)\n", total - failed_tests, total, g_checks);
    return failed_tests == 0 ? 0 : 1;
}
