#if !defined(__D7E6CC50_731F_4F20_A793_05B01551F71F__)
#define __D7E6CC50_731F_4F20_A793_05B01551F71F__
#include <libstl/include/libstl.hpp>
#include <libsys/include/libsys.hpp>
#include <dispatch/rapidjson.hpp>
#include <dlfcn.h>
#if defined(__OSWIN__)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <shlobj.h>
#elif defined(__OSLINUX__)
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h> // file locks
#include <netinet/in.h>
#include <pwd.h>      // getpwuid
#include <signal.h>   // kill
#include <spawn.h>    // posix_spawn
#include <sys/file.h> // flock
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/wait.h> // waitpid
#include <unistd.h>
#elif defined(__OSMAC__)
#include <netinet/in.h>
#include <unistd.h>
#include <sys/file.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <spawn.h>
#include <limits.h>
#include <pthread.h>
#include <semaphore.h>
#include <fcntl.h>
#include <libproc.h>
#include <mach-o/dyld.h>       // _NSGetExecutablePath
#include <pwd.h>               // getpwuid
#include <Security/Security.h> //coolies
// #include <Cocoa/Cocoa.h>
#include <CoreFoundation/CoreFoundation.h>
#include <ApplicationServices/ApplicationServices.h>
#include <ImageIO/ImageIO.h>
#include <CoreGraphics/CoreGraphics.h>
#endif

#include <wx/app.h>
#include <wx/checkbox.h>
#include <wx/dialog.h>
#include <wx/dynlib.h>
#include <wx/filefn.h>
#include <wx/filename.h>
#include <wx/font.h>
#include <wx/icon.h>
#include <wx/listctrl.h>
#include <wx/menu.h>
#include <wx/statusbr.h>
#include <wx/button.h>
#include <wx/icon.h>
#include <wx/msgdlg.h>
#include <wx/panel.h>
#include <wx/sizer.h>
#include <wx/statline.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/settings.h>
#include <wx/spinctrl.h>
#include <wx/stdpaths.h>
#include <wx/window.h>
#include <wx/string.h>
#include <wx/mdi.h>
#include <wx/image.h>
#include <wx/xml/xml.h>
#include <libwxui.hpp>

#include <brosdk/interface/brosdk.h>
#include "types.h"
#include "brosdk.hpp"
#include "config.h"
#include "resource_bundle.h"
#include "wxui/font.h"
#include "wxui/native_chrome.h"
#include "wxui/login.h"
#include "wxui/about.h"
#include "localization.hpp"
#include "wxui/frame.h"
#include "wxui/app.h"

/// /*_ Memade®（新生™） _**/
/// /*_ Sat, 25 Apr 2026 03:39:24 GMT _**/
/// /*_____ https://www.skstu.com/ _____ **/
#endif ///__D7E6CC50_731F_4F20_A793_05B01551F71F__
