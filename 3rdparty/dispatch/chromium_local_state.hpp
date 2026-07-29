#if !defined(__ED602BF5_73C8_4C28_BC60_9AC655C4C786__)
#define __ED602BF5_73C8_4C28_BC60_9AC655C4C786__

namespace chromium {

constexpr const char16_t kChromiumLocalStateFileName[] = u"Local State";

class ILocalState {
public:
  struct Browser {
    std::string shortcut_migration_version;
    inline void operator=(const Browser &other) {
      shortcut_migration_version = other.shortcut_migration_version;
    }
    inline void operator<<(const rapidjson::Value &val) {
      do {
        if (!val.IsObject())
          break;
        if (val.HasMember(XSVN(shortcut_migration_version)) &&
            val[XSVN(shortcut_migration_version)].IsString())
          shortcut_migration_version =
              val[XSVN(shortcut_migration_version)].GetString();
      } while (0);
    }
  };
  struct Autofill {
    std::string ablation_seed; //!@ "8UJnKsuLQ3U="
    inline void operator=(const Autofill &other) {
      ablation_seed = other.ablation_seed;
    }
    inline void operator<<(const rapidjson::Value &val) {
      do {
        if (!val.IsObject())
          break;
        if (val.HasMember(XSVN(ablation_seed)) &&
            val[XSVN(ablation_seed)].IsString())
          ablation_seed = val[XSVN(ablation_seed)].GetString();
      } while (0);
    }
  };
  struct OSCrypt {
    std::string app_bound_encrypted_key;
    bool audit_enabled = false;
    std::string encrypted_key;
    inline void operator=(const OSCrypt &other) {
      app_bound_encrypted_key = other.app_bound_encrypted_key;
      audit_enabled = other.audit_enabled;
      encrypted_key = other.encrypted_key;
    }
    inline void operator<<(const rapidjson::Value &val) {
      do {
        if (!val.IsObject())
          break;
        if (val.HasMember(XSVN(audit_enabled)) &&
            val[XSVN(audit_enabled)].IsBool())
          audit_enabled = val[XSVN(audit_enabled)].GetBool();
        if (val.HasMember(XSVN(encrypted_key)) &&
            val[XSVN(encrypted_key)].IsString())
          encrypted_key = val[XSVN(encrypted_key)].GetString();
        if (val.HasMember(XSVN(app_bound_encrypted_key)) &&
            val[XSVN(app_bound_encrypted_key)].IsString())
          app_bound_encrypted_key =
              val[XSVN(app_bound_encrypted_key)].GetString();
      } while (0);
    }
  };
  struct Policy {
    std::string last_statistics_update; //!@ "13417060694428490"
    inline void operator=(const Policy &other) {
      last_statistics_update = other.last_statistics_update;
    }
    inline void operator<<(const rapidjson::Value &val) {
      do {
        if (!val.IsObject())
          break;
        if (val.HasMember(XSVN(last_statistics_update)) &&
            val[XSVN(last_statistics_update)].IsString())
          last_statistics_update =
              val[XSVN(last_statistics_update)].GetString();
      } while (0);
    }
  };
  struct Intl {
    std::string app_locale; //!@ "zh-CN"
    inline void operator=(const Intl &other) {
      app_locale = other.app_locale;
    }
    inline void operator<<(const rapidjson::Value &val) {
      do {
        if (!val.IsObject())
          break;
        if (val.HasMember(XSVN(app_locale)) && val[XSVN(app_locale)].IsString())
          app_locale = val[XSVN(app_locale)].GetString();
      } while (0);
    }
  };

  struct Profile {
    std::string last_used; //!@ "Profile 3"
    std::vector<std::string>
        profiles_order; //!@ ["Profile 3", "Profile 2", "Profile 1"]
    std::vector<std::string> last_active_profiles; //!@ ["Profile 3"]

    inline void operator=(const Profile &other) {
      last_used = other.last_used;
      profiles_order = other.profiles_order;
      last_active_profiles = other.last_active_profiles;
    }
    inline void operator<<(const rapidjson::Value &val) {
      do {
        if (!val.IsObject())
          break;
        if (val.HasMember(XSVN(last_active_profiles)) &&
            val[XSVN(last_active_profiles)].IsArray()) {
          for (auto it = val[XSVN(last_active_profiles)].Begin();
               it != val[XSVN(last_active_profiles)].End(); ++it) {
            if (it->IsString())
              last_active_profiles.emplace_back(it->GetString());
          }
        }
        if (val.HasMember(XSVN(last_used)) && val[XSVN(last_used)].IsString())
          last_used = val[XSVN(last_used)].GetString();
        if (val.HasMember(XSVN(profiles_order)) &&
            val[XSVN(profiles_order)].IsArray()) {
          for (auto it = val[XSVN(profiles_order)].Begin();
               it != val[XSVN(profiles_order)].End(); ++it) {
            if (it->IsString())
              profiles_order.emplace_back(it->GetString());
          }
        }
      } while (0);
    }
  };

public:
  inline ILocalState();
  inline ~ILocalState();
  inline ILocalState(const std::string &);
  inline void operator=(const ILocalState &other) {
    browser = other.browser;
    os_crypt = other.os_crypt;
    policy = other.policy;
    autofill = other.autofill;
    intl = other.intl;
    profile = other.profile;
  }
  inline std::string GetLastProfileDirName() const {
    std::string result = "Default";
    do {
      if (profile.profiles_order.empty())
        break;
      auto tmp = profile.profiles_order.front();
      if (tmp.empty())
        break;
      result = tmp;
    } while (0);
    return result;
  }
  inline void operator<<(const std::string &data) {
    do {
      if (data.empty())
        break;
      rapidjson::Document doc;
      if (doc.Parse(data.data(), data.size()).HasParseError())
        break;
      if (doc.HasMember(XSVN(browser)) && doc[XSVN(browser)].IsObject())
        browser << doc[XSVN(browser)];
      if (doc.HasMember(XSVN(os_crypt)) && doc[XSVN(os_crypt)].IsObject())
        os_crypt << doc[XSVN(os_crypt)];
      if (doc.HasMember(XSVN(policy)) && doc[XSVN(policy)].IsObject())
        policy << doc[XSVN(policy)];
      if (doc.HasMember(XSVN(autofill)) && doc[XSVN(autofill)].IsObject())
        autofill << doc[XSVN(autofill)];
      if (doc.HasMember(XSVN(intl)) && doc[XSVN(intl)].IsObject())
        intl << doc[XSVN(intl)];
      if (doc.HasMember(XSVN(profile)) && doc[XSVN(profile)].IsObject())
        profile << doc[XSVN(profile)];
    } while (0);
  }

public:
  Browser browser;
  OSCrypt os_crypt;
  Policy policy;
  Autofill autofill;
  Intl intl;
  Profile profile;
};

inline ILocalState::ILocalState() = default;
inline ILocalState::ILocalState(const std::string &data) {
  *this << data;
}
inline ILocalState::~ILocalState() = default;

} // namespace chromium
/// /*_ Memade®（新生™） _**/
/// /*_ Wed, 04 Mar 2026 02:36:05 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__ED602BF5_73C8_4C28_BC60_9AC655C4C786__
