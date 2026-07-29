#if !defined(__88FCD203_72F0_497E_B9E6_6D775F49586D__)
#define __88FCD203_72F0_497E_B9E6_6D775F49586D__

class ProcessObjectCache {
public:
	static ProcessObjectCache* GetInstance() {
		static ProcessObjectCache* instance = new ProcessObjectCache();
		return instance;
	}
	template <typename T>
	void SetShared(const std::string& key, std::shared_ptr<T> ptr) {
		std::lock_guard<std::mutex> lock(mutex_);
		objects_[key] = ptr;
	}
	template <typename T>
	std::shared_ptr<T> GetShared(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = objects_.find(key);
		if (it == objects_.end()) {
			return nullptr;
		}
		return std::static_pointer_cast<T>(it->second);
	}
	template <typename T>
	void SetRaw(const std::string& key, T* ptr) {
		std::lock_guard<std::mutex> lock(mutex_);
		raw_pointers_[key] = static_cast<void*>(ptr);
	}
	template <typename T>
	T* GetRaw(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = raw_pointers_.find(key);
		if (it == raw_pointers_.end()) {
			return nullptr;
		}
		return static_cast<T*>(it->second);
	}
	bool Has(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		return objects_.find(key) != objects_.end() ||
			raw_pointers_.find(key) != raw_pointers_.end();
	}
	void Remove(const std::string& key) {
		std::lock_guard<std::mutex> lock(mutex_);
		objects_.erase(key);
		raw_pointers_.erase(key);
	}
	void Clear() {
		std::lock_guard<std::mutex> lock(mutex_);
		objects_.clear();
		raw_pointers_.clear();
	}

private:
	ProcessObjectCache();
	~ProcessObjectCache();
	ProcessObjectCache(const ProcessObjectCache&) = delete;
	ProcessObjectCache& operator=(const ProcessObjectCache&) = delete;

	mutable std::mutex mutex_;
	std::map<std::string, std::shared_ptr<void>> objects_;
	std::map<std::string, void*> raw_pointers_;
};

class ProcessCache {
public:
	using ValueType = std::variant<
		std::monostate,                        // 空值
		std::string,                           // 字符串
		int,                                   // 整数
		unsigned long long,                  // 无符号长整数
		double,                                // 浮点数
		bool,                                  // 布尔值
		std::vector<std::string>,              // 字符串列表
		std::map<std::string, std::string>     // 字符串字典
	>;

	static ProcessCache* GetInstance() {
		static ProcessCache* instance = new ProcessCache();
		return instance;
	}

	void SetString(const std::string& key, const std::string& value) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_[key] = value;
	}

	void SetInt(const std::string& key, int value) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_[key] = value;
	}

	void SetUll(const std::string& key, unsigned long long value) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_[key] = value;
	}

	void SetDouble(const std::string& key, double value) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_[key] = value;
	}

	void SetBool(const std::string& key, bool value) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_[key] = value;
	}

	void SetStringList(const std::string& key, const std::vector<std::string>& value) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_[key] = value;
	}

	void SetStringDict(const std::string& key, const std::map<std::string, std::string>& value) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_[key] = value;
	}

	std::optional<std::string> GetString(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = cache_.find(key);
		if (it == cache_.end()) {
			return std::nullopt;
		}
		if (auto* val = std::get_if<std::string>(&it->second)) {
			return *val;
		}
		return std::nullopt;
	}

	std::optional<int> GetInt(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = cache_.find(key);
		if (it == cache_.end()) {
			return std::nullopt;
		}
		if (auto* val = std::get_if<int>(&it->second)) {
			return *val;
		}
		return std::nullopt;
	}

	std::optional<unsigned long long> GetUll(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = cache_.find(key);
		if (it == cache_.end()) {
			return std::nullopt;
		}
		if (auto* val = std::get_if<unsigned long long>(&it->second)) {
			return *val;
		}
		return std::nullopt;
	}

	std::optional<double> GetDouble(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = cache_.find(key);
		if (it == cache_.end()) {
			return std::nullopt;
		}
		if (auto* val = std::get_if<double>(&it->second)) {
			return *val;
		}
		return std::nullopt;
	}

	std::optional<bool> GetBool(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = cache_.find(key);
		if (it == cache_.end()) {
			return std::nullopt;
		}
		if (auto* val = std::get_if<bool>(&it->second)) {
			return *val;
		}
		return std::nullopt;
	}

	std::optional<std::vector<std::string>> GetStringList(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = cache_.find(key);
		if (it == cache_.end()) {
			return std::nullopt;
		}
		if (auto* val = std::get_if<std::vector<std::string>>(&it->second)) {
			return *val;
		}
		return std::nullopt;
	}

	std::optional<std::map<std::string, std::string>> GetStringDict(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		auto it = cache_.find(key);
		if (it == cache_.end()) {
			return std::nullopt;
		}
		if (auto* val = std::get_if<std::map<std::string, std::string>>(&it->second)) {
			return *val;
		}
		return std::nullopt;
	}
	std::string GetStringOr(const std::string& key, const std::string& default_value) const {
		auto result = GetString(key);
		return result.value_or(default_value);
	}

	int GetIntOr(const std::string& key, int default_value) const {
		auto result = GetInt(key);
		return result.value_or(default_value);
	}

	double GetDoubleOr(const std::string& key, double default_value) const {
		auto result = GetDouble(key);
		return result.value_or(default_value);
	}

	bool GetBoolOr(const std::string& key, bool default_value) const {
		auto result = GetBool(key);
		return result.value_or(default_value);
	}

	std::vector<std::string> GetStringListOr(
		const std::string& key,
		const std::vector<std::string>& default_value) const {
		auto result = GetStringList(key);
		return result.value_or(default_value);
	}

	std::map<std::string, std::string> GetStringDictOr(
		const std::string& key,
		const std::map<std::string, std::string>& default_value) const {
		auto result = GetStringDict(key);
		return result.value_or(default_value);
	}
	bool Has(const std::string& key) const {
		std::lock_guard<std::mutex> lock(mutex_);
		return cache_.find(key) != cache_.end();
	}

	void Remove(const std::string& key) {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_.erase(key);
	}

	void Clear() {
		std::lock_guard<std::mutex> lock(mutex_);
		cache_.clear();
	}

	size_t Size() const {
		std::lock_guard<std::mutex> lock(mutex_);
		return cache_.size();
	}

	std::vector<std::string> GetAllKeys() const {
		std::lock_guard<std::mutex> lock(mutex_);
		std::vector<std::string> keys;
		keys.reserve(cache_.size());
		for (const auto& pair : cache_) {
			keys.push_back(pair.first);
		}
		return keys;
	}

private:
	ProcessCache();
	~ProcessCache();
	ProcessCache(const ProcessCache&) = delete;
	ProcessCache& operator=(const ProcessCache&) = delete;
	mutable std::mutex mutex_;
	std::map<std::string, ValueType> cache_;
};
inline ProcessCache::ProcessCache() {}
inline ProcessCache::~ProcessCache() {}
inline ProcessObjectCache::ProcessObjectCache() {}
inline ProcessObjectCache::~ProcessObjectCache() {}
/// /*_ BroSDK®（辰链™） _**/
/// /*_ Sat, 22 Nov 2025 06:09:41 GMT _**/
/// /*_____ https://www.chenlian.com/ _____ **/
#endif///__88FCD203_72F0_497E_B9E6_6D775F49586D__