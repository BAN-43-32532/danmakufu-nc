module dnc.app;
import dnc.engine.session;

#ifdef DNH_SESSION_TEST
extern "C++" {
bool session_checkpoint(unsigned);
void session_release(unsigned);
}
#endif

using engine::session::Step;

Step release_step(engine::session::EngineCore& owner) {
  auto step = owner.pop();
#ifdef DNH_SESSION_TEST
  session_release(static_cast<unsigned>(step));
#endif
  return step;
}

bool claim(engine::session::EngineCore& owner, Step step) {
  if (!owner.acquired(step)) return false;
#ifdef DNH_SESSION_TEST
  return session_checkpoint(static_cast<unsigned>(step));
#else
  return true;
#endif
}
