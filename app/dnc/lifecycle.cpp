module dnc.app;
import dnc.engine.session;

#ifdef DNC_SESSION_TEST
extern "C++" {
auto session_checkpoint(unsigned) -> bool;
auto session_release(unsigned) -> void;
auto session_starting(Application&) -> void;
}
#endif

using engine::session::Step;

auto release_step(engine::session::EngineCore& owner) -> Step {
  auto step = owner.pop();
#ifdef DNC_SESSION_TEST
  session_release(static_cast<unsigned>(step));
#endif
  return step;
}

auto claim(engine::session::EngineCore& owner, Step step) -> bool {
  if (!owner.acquired(step)) return false;
#ifdef DNC_SESSION_TEST
  return session_checkpoint(static_cast<unsigned>(step));
#else
  return true;
#endif
}

auto Application::start_system() -> bool {
  if (!claim(core, Step::system)) return false;
#ifdef DNC_SESSION_TEST
  session_starting(*this);
#endif
  reset();
  return true;
}
