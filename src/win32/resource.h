/**
 * @file src/win32/resource.h
 * @brief Resource and command ids shared by the Windows code and pingmonster.rc.
 */
#pragma once
#define IDI_APP        1  ///< Program icon.
#define IDD_HOST     100  ///< Dialog: add or edit a host.
#define IDD_GROUP    101  ///< Dialog: add or edit a group.
#define IDD_HOSTS    102  ///< Settings page: hosts.
#define IDD_GROUPS   103  ///< Settings page: groups.
#define IDD_COLORS   104  ///< Settings page: colors.
#define IDD_GENERAL  105  ///< Settings page: general options.

#define IDR_MENU     106  ///< Menu bar of the main window.

#define IDD_SCAN     107  ///< Dialog: scan a subnet.

#define IDC_NAME     201  ///< Name field.
#define IDC_ADDRESS  202  ///< Address field.
#define IDC_GROUP    203  ///< Group list with text entry.
#define IDC_EVERY    204  ///< Interval field.
#define IDC_EVERYUD  205  ///< Up-down control of IDC_EVERY.
#define IDC_PINNED   206  ///< "Always show" check box.
#define IDC_ENABLED  207  ///< "Ping" check box.

#define IDC_LIST     210  ///< List on the Hosts and Groups pages.
#define IDC_ADD      211  ///< Add button.
#define IDC_EDIT     212  ///< Edit button.
#define IDC_REMOVE   213  ///< Remove button.
#define IDC_TOGGLE   214  ///< Pause / Resume button.
#define IDC_PIN      215  ///< Always show button; exists on the Hosts page only.
#define IDC_UP       216  ///< Move up button.
#define IDC_DOWN     217  ///< Move down button.

#define IDC_RESET    220  ///< Restore default colors button.
#define IDC_COLOR0   230  ///< First color button; one per state follows.
#define IDC_LABEL0   240  ///< First state name; one per state follows.
#define IDC_HELP0    250  ///< First state explanation; one per state follows.

#define IDC_TIMEOUT  260  ///< Reply timeout field.
#define IDC_TIMEOUTUD 261 ///< Up-down control of IDC_TIMEOUT.
#define IDC_MISSES   262  ///< Failed pings field.
#define IDC_MISSESUD 263  ///< Up-down control of IDC_MISSES.
#define IDC_TOP      264  ///< "Keep on top" check box.
#define IDC_PATH     265  ///< Path of the settings file.

#define IDM_ADD      300  ///< Toolbar: add a host. The toolbar ids must stay consecutive.
#define IDM_PINGALL  301  ///< Toolbar: ping all now.
#define IDM_PAUSEALL 302  ///< Toolbar: pause or resume all.
#define IDM_SETTINGS 303  ///< Toolbar: open Settings.
#define IDM_PING     310  ///< Host menu: ping now.
#define IDM_TOGGLE   311  ///< Host menu: pause or resume.
#define IDM_PIN      312  ///< Host menu: always show, or move to the list.
#define IDM_EDIT     313  ///< Host menu: edit.
#define IDM_REMOVE   314  ///< Host menu: remove.
#define IDM_GROUP    315  ///< Group menu: pause or resume.
#define IDM_OPEN     320  ///< File menu: open a settings file.
#define IDM_SAVE     321  ///< File menu: save.
#define IDM_SAVEAS   322  ///< File menu: save under another name.
#define IDM_EXIT     323  ///< File menu: exit.

#define IDM_SCAN     330  ///< Tools menu: scan a subnet.

#define IDC_SUBNET   270  ///< Subnet list with text entry.
#define IDC_SCAN     271  ///< Scan or Stop button.
#define IDC_PROGRESS 272  ///< Progress bar.
#define IDC_STATUS   273  ///< Status text.
#define IDC_NOTE     274  ///< Note about the group.

#define IDC_FONT     280  ///< Choose font button.
#define IDC_FONTNAME 281  ///< Name and size of the host list font.
#define IDC_FONTRESET 282 ///< Use system font button.

#define IDM_LARGER   340  ///< View menu: larger font.
#define IDM_SMALLER  341  ///< View menu: smaller font.
#define IDM_FONTSIZE 342  ///< View menu: system font size.
#define IDM_EXPAND   343  ///< View and context menus: expand all groups.
#define IDM_COLLAPSE 344  ///< View and context menus: collapse all groups.

#define IDC_TCPPORT  290  ///< TCP port field.
#define IDC_ARP      291  ///< "Try ARP" check box.
#define IDC_LOG      292  ///< "Write a log" check box.
#define IDC_LOGPINGS 293  ///< "Log every ping" check box.
#define IDC_LOGFILE  294  ///< Path of the log file.
#define IDC_LOGBROWSE 295 ///< Browse button for the log file.
