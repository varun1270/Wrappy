#include "common.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "device_info.h"

static void test_files(void) {
    char output[] =
        "regular file|42183|1770190797|./b (1)|x.pdf\n"
        "stat: './broken': No such file or directory\n"
        "directory|3488|1704162614|./Music\r\n"
        "regular empty file|0|1770190799|./A.txt\n"
        "directory|3488|1704162615|./dcim";
    size_t count;
    struct sc_device_file *files = sc_device_info_parse_files(output, &count);
    assert(count == 4);

    sc_device_info_sort_files(files, count, false);
    assert(!strcmp(files[0].name, "dcim") && files[0].directory);
    assert(!strcmp(files[1].name, "Music"));
    assert(!strcmp(files[2].name, "A.txt") && !files[2].directory);
    assert(!strcmp(files[3].name, "b (1)|x.pdf"));
    assert(files[3].size == 42183);
    assert(files[3].modified == 1770190797);

    sc_device_info_sort_files(files, count, true);
    assert(!strcmp(files[0].name, "dcim"));
    assert(!strcmp(files[2].name, "A.txt"));
    free(files);

    char empty[] = "";
    files = sc_device_info_parse_files(empty, &count);
    assert(!files && !count);
}

static void test_apps(void) {
    char output[] =
        "wrappy 5.2\n"
        "[server] INFO: List of apps:\n"
        " * Settings                       com.android.settings\n"
        " - My app                         org.example.app\n"
        " - An application having a very long name\n"
        "                                  org.example.long_name\n"
        " - camera                         org.example.camera\n";
    size_t count;
    struct sc_device_app *apps = sc_device_info_parse_apps(output, &count);
    assert(count == 4);
    assert(!strcmp(apps[0].name, "An application having a very long name"));
    assert(!strcmp(apps[0].package, "org.example.long_name"));
    assert(!strcmp(apps[1].name, "camera"));
    assert(!strcmp(apps[2].name, "My app"));
    assert(!strcmp(apps[2].package, "org.example.app") && !apps[2].system);
    assert(!strcmp(apps[3].name, "Settings") && apps[3].system);
    free(apps);
}

static void test_notifications(void) {
    char output[] =
        "Current Notification Manager state:\n"
        "  Notification List:\n"
        "    NotificationRecord(0x01: pkg=android user=UserHandle{-1} id=1)\n"
        "            when=5\n"
        "                android.title=String (System)\n"
        "    NotificationRecord(0x02: pkg=org.chat user=UserHandle{0} id=2)\n"
        "            when=1000\n"
        "                android.title=String (Alice (work))\n"
        "                android.text=SpannableString (Hi :))\n"
        "    NotificationRecord(0x03: pkg=org.empty user=UserHandle{0} id=3)\n"
        "            when=3000\n"
        "                android.title=null\n"
        "    NotificationRecord(0x04: pkg=org.mail user=UserHandle{0} id=4)\n"
        "            when=2000\n"
        "                android.title=String (Mail)\n"
        "                android.text=null\n"
        "    NotificationRecord(0x05: pkg=org.mail user=UserHandle{0} id=5)\n"
        "            when=2000\n"
        "                android.title=String (Mail)\n"
        "other:\n"
        "                android.title=String (Not a notification)\n";
    size_t count;
    struct sc_device_notification *list =
        sc_device_info_parse_notifications(output, &count);
    assert(count == 2);
    assert(!strcmp(list[0].package, "org.mail"));
    assert(!strcmp(list[0].title, "Mail"));
    assert(!*list[0].text);
    assert(!strcmp(list[1].package, "org.chat"));
    assert(!strcmp(list[1].title, "Alice (work)"));
    assert(!strcmp(list[1].text, "Hi :)"));
    assert(list[1].when == 1000);
    assert(list[0].id != list[1].id);
    free(list);
}

static void test_battery(void) {
    struct sc_device_battery battery = sc_device_info_parse_battery(
        "Current Battery Service state:\n  AC powered: false\n"
        "  USB powered: true\n  status: 2\n  level: 49\n  scale: 100\n");
    assert(battery.level == 49);
    assert(battery.charging);
    battery = sc_device_info_parse_battery("error");
    assert(battery.level == -1);
    assert(!battery.charging);
}

static void test_format_size(void) {
    char buf[32];
    sc_device_info_format_size(0, buf, sizeof(buf));
    assert(!strcmp(buf, "0 bytes"));
    sc_device_info_format_size(1400000, buf, sizeof(buf));
    assert(!strcmp(buf, "1.4 MB"));
    sc_device_info_format_size(999999, buf, sizeof(buf));
    assert(!strcmp(buf, "1.0 MB"));
    sc_device_info_format_size(UINT64_C(25000000000), buf, sizeof(buf));
    assert(!strcmp(buf, "25 GB"));
}

int main(int argc, char *argv[]) {
    (void) argc;
    (void) argv;
    test_files();
    test_apps();
    test_notifications();
    test_battery();
    test_format_size();
    return 0;
}
