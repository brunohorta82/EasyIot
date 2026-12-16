#pragma once
#include <string.h>

/**
 * Whether the web panel and its HTTP API ask for a password.
 *
 * Like a Shelly, the panel is open by default: the protection is a choice the
 * user makes in Sistema → «Acesso ao painel». There is no separate flag: an
 * empty apiPassword means «no password», so the configuration file keeps its
 * format and the panel reads the choice back as /config's apiAuth.
 *
 * No Arduino in here, so tools/test_panel_auth.cpp runs it on the host. The
 * check itself is authorizeRequest() in src/WebServer.cpp; loading, saving and
 * POST /config are in src/ConfigOnofre.cpp.
 *
 * Migration (9.275): every board up to 9.274 was born with admin / xpto and the
 * file kept that pair, or no apiPassword at all, which meant the same default.
 * Both now load as «no password». A password the user changed is kept, and so
 * is the protection it gave.
 */
namespace panelauth
{
  /** The password every board had until 9.274, unless its owner changed it. */
  constexpr const char *LEGACY_DEFAULT_PASSWORD = "xpto";

  /** True when the panel and the API ask for a password. */
  inline bool required(const char *password)
  {
    return password != nullptr && password[0] != '\0';
  }

  /**
   * The password to run with, from what the configuration file holds:
   * nullptr when the file has no apiPassword. The old default is no password.
   */
  inline const char *fromStored(const char *stored)
  {
    if (stored == nullptr || strcmp(stored, LEGACY_DEFAULT_PASSWORD) == 0)
      return "";
    return stored;
  }

  /**
   * POST /config. current: the password in use. hasAuth/auth: whether the
   * request carries apiAuth and its value. submitted: its apiPassword, nullptr
   * when absent; the panel's mask (hidden) means «unchanged».
   *
   * apiAuth false turns the protection off whatever else came. A new password
   * turns it on. An empty apiPassword is no password, as it is in the file.
   */
  inline const char *afterUpdate(const char *current, bool hasAuth, bool auth,
                                 const char *submitted, const char *hidden)
  {
    if (hasAuth && !auth)
      return "";
    if (submitted != nullptr && (hidden == nullptr || strcmp(submitted, hidden) != 0))
      return submitted;
    return current;
  }

  /**
   * A request that asks for the protection (apiAuth true) must leave a
   * password to ask for: refused before anything changes otherwise.
   */
  inline bool updateAcceptable(const char *current, bool hasAuth, bool auth,
                               const char *submitted, const char *hidden)
  {
    if (!hasAuth || !auth)
      return true;
    return required(afterUpdate(current, hasAuth, auth, submitted, hidden));
  }
} // namespace panelauth
