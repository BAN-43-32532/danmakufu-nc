#include "DnhCommon.hpp"
import std;
#include "DnhGcLibImpl.hpp"
import dnc.engine.unicode;
import dnc.engine.platform;
/**********************************************************
//ErrorDialog
**********************************************************/
bool ErrorDialog::ShowModal(std::wstring msg)
{
	if (headless) return false;
	auto const text = engine::text::to_utf8(msg).value_or("Unknown error");
	auto const log = PathProperty::GetModuleDirectory() + PathProperty::GetModuleName() + L".log";
	auto const path = GetFileAttributesW(log.c_str()) == INVALID_FILE_ATTRIBUTES
		? std::string{} : engine::text::to_utf8(log).value_or("");
	std::string_view body(text);
	auto take_line = [&] {
		auto line = body.substr(0, body.find_first_of("\r\n"));
		body.remove_prefix(line.size());
		while (!body.empty() && (body.front() == '\r' || body.front() == '\n')) body.remove_prefix(1);
		return line;
	};
	auto const first = take_line();
	bool const split = !body.empty() && first.size() <= 120;
	auto const summary = split ? take_line() : first;
	return engine::platform::show_error_dialog({
		.heading = split ? first : "Application error", .summary = summary, .details = body,
		.log_path = path, .owner_hwnd = owner_
	}) == engine::platform::DialogAction::closed;
}
