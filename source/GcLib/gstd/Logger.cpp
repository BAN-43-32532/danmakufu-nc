#include "Logger.hpp"
#include <expected>
#include <memory>
#include "EngineServices.hpp"
import dnh.engine.core.types;

using namespace gstd;

/**********************************************************
//Logger
**********************************************************/
Logger* Logger::top_ = NULL;
Logger::Logger()
{
}
Logger::~Logger()
{
	listLogger_.clear();
	if (top_ == this)
		top_ = NULL;
}
void Logger::_WriteChild(SYSTEMTIME& time, std::wstring str)
{
	_Write(time, str);
	std::list<ref_count_ptr<Logger>>::iterator itr = listLogger_.begin();
	for (; itr != listLogger_.end(); itr++) {
		(*itr)->_Write(time, str);
	}
}

void Logger::Write(std::wstring str)
{
	SYSTEMTIME systemTime;
	GetLocalTime(&systemTime);
	this->_WriteChild(systemTime, str);
}

/**********************************************************
//FileLogger
**********************************************************/
struct FileLogger::State {
	engine::log::FileLog fallback;
	engine::log::FileLog* log = &fallback;
};

FileLogger::FileLogger() : sizeMax_(10 * 1024 * 1024), state_(std::make_unique<State>()) {}
FileLogger::~FileLogger() = default;

void FileLogger::BindLog(EngineServices& services)
{
	state_->log = &services.log;
}

void FileLogger::Clear()
{
	Lock lock(lock_);
	if (!bEnable_) return;
	state_->log->close();
	File(path_).Delete();
	File(path2_).Delete();
	(void)state_->log->open(path_, sizeMax_);
}

bool FileLogger::Initialize(bool enable)
{
	return Initialize(std::wstring{}, enable);
}

bool FileLogger::Initialize(std::wstring path, bool enable)
{
	bEnable_ = enable;
	if (path.empty()) path = PathProperty::GetModuleDirectory() + PathProperty::GetModuleName() + L".log";
	return SetPath(std::move(path));
}

bool FileLogger::SetPath(std::wstring path)
{
	Lock lock(lock_);
	state_->log->close();
	if (!bEnable_) return false;
	path_ = std::move(path);
	path2_ = path_ + L"_";
	File file(path_);
	if (!file.IsExists()) file.CreateDirectory();
	return state_->log->open(path_, sizeMax_).has_value();
}

void FileLogger::SetMaxFileSize(int size)
{
	Lock lock(lock_);
	sizeMax_ = size;
	state_->log->set_limit(size);
}

void FileLogger::_Write(SYSTEMTIME&, std::wstring str)
{
	if (!bEnable_) return;
	Lock lock(lock_);
	state_->log->write(str);
}
