#include <libstl.hpp>
using namespace stl;

MainProc::MainProc(const MainProcCb& callback) : callback_(callback) {
	if (callback_) {
		Proc();
	}
	else {
		std::cerr << "Callback function is not valid!" << std::endl;
	}
}
void MainProc::Proc() {
	std::string input;
	do {
		input.clear();
		std::getline(std::cin, input);
		if (input.empty()) {
			continue;
		}
		bool exit_flag = false;
		callback_(input, exit_flag);
		if (exit_flag || std::cin.eof()) {
			break;
		}
	} while (true);
}


std::string Encrypt::MemadeDecode(const std::string& _____) {
	std::string ___ = _____;
	std::string __________;
	if (___.empty()) {
		return __________;
	}
	auto _________ = ___.rfind(0x21);
	if (_________ == std::string::npos) {
		return __________;
	}
	else {
		___.erase(_________, ___.size() - _________);
		___.push_back(0x21);
	}
	if (0x23 != ___.front() || 0x21 != ___.back()) {
		return __________;
	}
	___.erase(___.begin());
	___.pop_back();
	const unsigned char _[5] = { 0xfc, 0xf8, 0xf0, 0xe0, 0xc0 };
	int ________ = 2;
	int _______ = 0;
	unsigned char _1, _2, _3;
	for (auto _0 = ___.begin(); _0 != ___.end(); ++_0) {
		if ((*_0 - 0x3c) >= 0) {
			_1 = static_cast<unsigned char>(*_0 - 0x3c);
		}
		else {
			break;
		}
		if ((_______ + 6) >= 8) {
			_2 = (_3 | ((_1 & 0x3f) >> (6 - ________)));
			__________.push_back(static_cast<char>(_2));
			_______ = 0;
			if (________ < 6) {
				________ += 2;
			}
			else {
				________ = 2;
				continue;
			}
		}
		_3 = ((_1 << ________) & _[________ - 2]);
		_______ += (8 - ________);
	}
	return __________;
}
std::string Encrypt::MemadeEncode(const std::string& ___) {
	std::string _;
	size_t _0 = ___.size();
	unsigned char* _1 = (unsigned char*)___.c_str();
	int _2 = 0;
	unsigned char _3 = 0, _4 = 0;
	for (decltype(_0) i = 0; i < _0; i++) {
		_3 = ((_4 | (_1[i] >> (2 + _2))) & 0x3f);
		_4 = (((_1[i] << (8 - (2 + _2))) >> 2) & 0x3f);
		_2 += 2;
		if (_2 < 6) {
			_.push_back(_3 + 0x3c);
		}
		else {
			_.push_back(_3 + 0x3c);
			_.push_back(_4 + 0x3c);

			_2 = 0;
			_4 = 0;
		}
	}
	if (_2 > 0) {
		_.push_back(_4 + 0x3c);
	}
	if (!_.empty()) {
		_.insert(0, sizeof(char), 0x23);
		_.push_back(0x21);
	}
	return _;
}