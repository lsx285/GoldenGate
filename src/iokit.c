#include "mig.h"

enum { NOT_FOUND = (i32)0xE00002F0, NO_DEVICE = (i32)0xE00002C0, BAD_ARGUMENT = (i32)0xE00002C2, UNSUPPORTED = (i32)0xE00002C7, NOT_PRIVILEGED = (i32)0xE00002C1, NO_MEMORY = (i32)0xE00002BD };
enum : u32 { DICTIONARY = 1, ARRAY, SET, NUMBER, SYMBOL = 8, CHARS, DATA, FLAG, END = 0x80000000 };
enum { RECURSIVE = 1, PARENTS = 2 };
#define ENTRY 0x100000100
enum { ROOT, PLATFORM, POWER, RESOURCES, CHOSEN, MANIFEST, DEFAULTS, PRODUCT, OPTIONS, SURFACE, HID, DRIVE, WHOLE, PARTITIONS, STORE, SCHEME, DISK, CONTAINER, SYSTEM_VOLUME, BOOT_VOLUME, USER_VOLUME, POINTER, KEYBOARD, KEYSTORE, LIFS, BLUETOOTH, NODES };

typedef struct Property {
    const char *name;
    u32 type, size;
    const char *text;
    u64 number;
    const struct Property *item;
} Property;

#define STR(name, s) {name, CHARS, sizeof s - 1, s}
#define BYTES(name, s) {name, DATA, sizeof s, s}
#define PADDED(name, n, s) {name, DATA, n, (const char[n]){s}}
#define CELL(name, v) {name, DATA, 4, (const char *)&(const u32){v}}
#define WORD(name, v) {name, NUMBER, 32, .number = (v)}
#define LONG(name, v) {name, NUMBER, 64, .number = (v)}
#define DICT(name, items) {name, DICTIONARY, countof(items), .item = (items)}

static const Property HID_INPUT[] = {
    LONG("HIDClickTime", 500000000), {"HIDClickSpace", ARRAY, 2, .number = 5}, LONG("HIDKeyRepeat", 83333333), LONG("HIDInitialKeyRepeat", 500000000),
    LONG("HIDPointerAcceleration", 45056), LONG("HIDMouseAcceleration", 45056), LONG("HIDTrackpadAcceleration", 45056), LONG("HIDScrollAcceleration", 20480),
    LONG("HIDMouseScrollAcceleration", 20480), LONG("HIDTrackpadScrollAcceleration", 20480), LONG("HIDWaitCursorFrameInterval", 16666667), WORD("HIDPointerButtonMode", 2),
    WORD("HIDScrollZoomModifierMask", 0x40000), WORD("HIDFKeyMode", 0), WORD("HIDF12EjectDelay", 250), WORD("HIDSlowKeysDelay", 0),
    WORD("HIDStickyKeysDisabled", 0), WORD("HIDStickyKeysOn", 0), WORD("HIDStickyKeysShiftToggles", 0), WORD("HIDMouseKeysOn", 0),
    WORD("HIDMouseKeysOptionToggles", 0), LONG("HIDAutoDimThreshold", 300000000000), {"HIDKeyboardModifierMappingPairs", ARRAY, 0},
};

static const Property INTERCONNECT[] = {STR("Physical Interconnect", "Apple Fabric"), STR("Physical Interconnect Location", "Internal")};
static const Property ICON[] = {STR("CFBundleIdentifier", "com.apple.iokit.IOStorageFamily"), STR("IOBundleResourceFile", "Internal.icns")};

#define HID_SERVICE(page, usage, product) \
    {"HIDServiceSupport", FLAG, 1}, {"DeviceUsagePairs", ARRAY, 1, .item = &(const Property)DICT(nullptr, ((const Property[]){WORD("DeviceUsagePage", page), WORD("DeviceUsage", usage)}))}, \
    WORD("PrimaryUsagePage", page), WORD("PrimaryUsage", usage), STR("Transport", "USB"), STR("Product", product), WORD("VendorID", 1452), WORD("ProductID", 591), \
    WORD("LocationID", usage), WORD("QueueSize", 16384)

#define MEDIA(unit, number, minor, whole, id, content) \
    STR("BSD Name", "disk" #unit number), WORD("BSD Major", 1), WORD("BSD Minor", minor), WORD("BSD Unit", unit), STR("UUID", id), \
    {"Whole", FLAG, whole}, {"Open", FLAG, 1}, {"Writable", FLAG, 1}, {"Ejectable", FLAG, 0}, {"Removable", FLAG, 0}, \
    LONG("Size", DISK_SIZE), LONG("Preferred Block Size", 4096), LONG("Logical Block Size", 4096), LONG("Physical Block Size", 4096), STR("Content", content), STR("Content Hint", content)

#define GROUP "3E1E5D0C-27A3-4B0E-9C55-476F6C640015"
#define VOLUME(title, number, minor, id, role, value, group) {title, "AppleAPFSVolume:IOMedia:IOStorage:IOService:IORegistryEntry:OSObject", CONTAINER, false, { \
    {"Leaf", FLAG, 1}, MEDIA(1, "s" number, minor, 0, id, "41504653-0000-11AA-AA11-00306543ECAC"), STR("FullName", title), STR("Status", "Online"), STR("Sealed", "No"), \
    {"CaseSensitive", FLAG, 0}, {"EnhancedAPFS", FLAG, 0}, {"autodiskmount", FLAG, 0}, STR("VolGroupUUID", group), STR("VolGroupMntFromName", "/dev/disk1s" number), \
    WORD("RoleValue", value), {"Role", ARRAY, 1, .item = &(const Property)STR(nullptr, role)}, \
}}

static const struct {
    const char *name, *classes;
    u32 parent;
    bool tree;
    Property property[48];
} NODE[NODES] = {
    [ROOT] = {"Root", "IORegistryEntry:OSObject", ROOT, true},
    [PLATFORM] = {"VMA2MACOSAP", "IOPlatformExpertDevice:IOService:IORegistryEntry:OSObject", ROOT, true, {
        STR("IOPlatformUUID", "3E1E5D0C-27A3-4B0E-9C55-476F6C64656E"),
        STR("IOPlatformSerialNumber", "GOLDENGATE01"),
        BYTES("model", "VirtualMac2,1"),
        BYTES("compatible", "VMA2MACOSAP\0VirtualMac2,1\0AppleVirtualPlatformARM"),
        BYTES("manufacturer", "Apple Inc."),
        BYTES("target-type", "VMA2MACOS"),
        BYTES("target-sub-type", "VMA2MACOSAP"),
        PADDED("platform-name", 32, "vmapple2"),
        PADDED("serial-number", 32, "GOLDENGATE01"),
        PADDED("model-number", 32, "VM001"),
        PADDED("region-info", 32, "LL/A"),
    }},
    [POWER] = {"IOPMrootDomain", "IOPMrootDomain:IOService:IORegistryEntry:OSObject", PLATFORM, false, {
        LONG("System Capabilities", 15),
        {"IOSleepSupported", FLAG, 1},
    }},
    [RESOURCES] = {"IOResources", "IOResources:IOService:IORegistryEntry:OSObject", ROOT},
    [CHOSEN] = {"chosen", "IOService:IORegistryEntry:OSObject", PLATFORM, true, {
        CELL("board-id", 0x20),
        CELL("chip-id", 0xFE00),
        PADDED("unique-chip-id", 8, "GoldenG"),
        CELL("security-domain", 1),
        CELL("production-cert", 1),
        CELL("certificate-production-status", 1),
        CELL("certificate-security-mode", 1),
        CELL("effective-production-status-ap", 1),
        CELL("effective-security-mode-ap", 1),
        CELL("development-cert", 0),
        CELL("debug-enabled", 0),
        CELL("secure-boot", 1),
        CELL("chip-epoch", 1),
        CELL("image4-cert-type", 0),
        CELL("internal-use-only-unit", 0),
        CELL("engineering-use-only-unit", 0),
        CELL("ephemeral-storage", 0),
        CELL("display-rotation", 0),
        CELL("display-scale", 2),
        BYTES("crypto-hash-method", "sha2-384"),
    }},
    [MANIFEST] = {"manifest-properties", "IOService:IORegistryEntry:OSObject", CHOSEN, true, {
        {"augs", DATA, 8, (const char *)&(const u64){1}},
        BYTES("name", "manifest-properties"),
    }},
    [DEFAULTS] = {"defaults", "IOPlatformDevice:IOService:IORegistryEntry:OSObject", PLATFORM, true, {
        CELL("vmm-present", 1),
        CELL("has-xart", 1),
        {"no-effaceable-storage", DATA, 0, ""},
        {"ean-storage-present", DATA, 0, ""},
        CELL("kern.vm_compressor", 4),
        CELL("sleep-disabled", 1),
        BYTES("name", "defaults"),
        CELL("force-sep-nonce", 1),
        CELL("avp-encryption-version", 0),
    }},
    [PRODUCT] = {"product", "IOPlatformDevice:IOService:IORegistryEntry:OSObject", PLATFORM, true, {
        BYTES("product-name", "Apple Virtual Machine 1"),
        BYTES("product-description", "virtual machine for ARM-v8.4 with Apple Silicon extensions"),
        BYTES("product-soc-name", "Apple M1 (Virtual)"),
        BYTES("fdr-product-type", "VirtualMac2,1"),
        BYTES("sub-product-type", "VirtualMac2,1"),
        BYTES("unique-model", "VMA2MACOSAP"),
        BYTES("compatible-app-variant", "MacFamily20,1"),
        BYTES("compatible-device-fallback", "iPad8,6"),
        BYTES("app-macho-architecture", "arm64"),
        BYTES("mobiledevice-min-ver", "1827.100.14"),
        BYTES("partition-style", "macOS"),
        BYTES("graphics-featureset-class", "APPLE7"),
        BYTES("graphics-featureset-fallbacks", "APPLE6:APPLE5:APPLE4:APPLE3:APPLE3v1:APPLE2:APPLE1:GLES2,0"),
        BYTES("artwork-device-idiom", "mac"),
        BYTES("artwork-display-gamut", "P3"),
        BYTES("artwork-dynamic-displaymode", "0"),
        CELL("artwork-device-subtype", 0),
        CELL("artwork-scale-factor", 2),
        BYTES("chrome-identifier", "0"),
        BYTES("framebuffer-identifier", "0"),
        CELL("device-perf-memory-class", 16),
        CELL("has-virtualization", 1),
        CELL("has-applelpm", 0),
        CELL("has-boot-chime", 0),
        CELL("has-exclaves", 0),
        CELL("exclaves-enabled", 0),
        CELL("builtin-mics", 0),
        CELL("location-reminders", 0),
        CELL("assistant", 0),
        CELL("dictation", 0),
        CELL("allow-32bit-apps", 1),
        CELL("allow-hactivation", 1),
        CELL("single-stage-boot", 1),
        CELL("dual-iboot-support", 1),
        CELL("atomic-firmware-update-support", 1),
        CELL("sandman-support", 0),
        CELL("dali-mode", 0),
        CELL("ephemeral-data-mode", 0),
        CELL("lockdown-certtype", 0),
        CELL("udid-version", 3),
        CELL("ui-weather-quality", 100),
        CELL("RF-exposure-separation-distance", 5),
    }},
    [OPTIONS] = {"options", "IODTNVRAM:IOService:IORegistryEntry:OSObject", PLATFORM, true},
    [SURFACE] = {"IOSurfaceRoot", "IOSurfaceRoot:IOService:IORegistryEntry:OSObject", RESOURCES},
    [HID] = {"IOHIDSystem", "IOHIDSystem:IOService:IORegistryEntry:OSObject", RESOURCES, false, {DICT("HIDParameters", HID_INPUT)}},
    [DRIVE] = {"GoldenGateDisk", "IOBlockStorageDevice:IOService:IORegistryEntry:OSObject", PLATFORM, false, {DICT("Protocol Characteristics", INTERCONNECT), DICT("IOMediaIcon", ICON)}},
    [WHOLE] = {"GoldenGate Media", "IOMedia:IOStorage:IOService:IORegistryEntry:OSObject", DRIVE, false, {{"Leaf", FLAG, 0}, MEDIA(0, "", 0, 1, "3E1E5D0C-27A3-4B0E-9C55-476F6C640000", "GUID_partition_scheme"), DICT("IOMediaIcon", ICON)}},
    [PARTITIONS] = {"IOGUIDPartitionScheme", "IOGUIDPartitionScheme:IOPartitionScheme:IOStorage:IOService:IORegistryEntry:OSObject", WHOLE, false, {
        STR("IOClass", "IOGUIDPartitionScheme"), STR("IOProviderClass", "IOMedia"), STR("Content Mask", "GUID_partition_scheme"), STR("UUID", "3E1E5D0C-27A3-4B0E-9C55-476F6C640000"),
    }},
    [STORE] = {"Container", "IOMedia:IOStorage:IOService:IORegistryEntry:OSObject", PARTITIONS, false, {
        {"Leaf", FLAG, 0}, MEDIA(0, "s2", 2, 0, "3E1E5D0C-27A3-4B0E-9C55-476F6C640002", "7C3457EF-0000-11AA-AA11-00306543ECAC"), WORD("Partition ID", 2), LONG("GPT Attributes", 0),
    }},
    [SCHEME] = {"AppleAPFSContainerScheme", "AppleAPFSContainerScheme:IOStorage:IOService:IORegistryEntry:OSObject", STORE, false, {
        STR("IOClass", "AppleAPFSContainerScheme"), STR("IOProviderClass", "IOMedia"), {"APFSComposited", FLAG, 0},
    }},
    [DISK] = {"AppleAPFSMedia", "AppleAPFSMedia:IOMedia:IOStorage:IOService:IORegistryEntry:OSObject", SCHEME, false, {{"Leaf", FLAG, 0}, MEDIA(1, "", 4, 1, "3E1E5D0C-27A3-4B0E-9C55-476F6C640001", "EF57347C-0000-11AA-AA11-00306543ECAC")}},
    [CONTAINER] = {"AppleAPFSContainer", "AppleAPFSContainer:IOPartitionScheme:IOStorage:IOService:IORegistryEntry:OSObject", DISK, false, {
        STR("IOClass", "AppleAPFSContainer"), STR("IOProviderClass", "IOMedia"), STR("UUID", "3E1E5D0C-27A3-4B0E-9C55-476F6C640001"), STR("Status", "Online"),
        LONG("Logical Block Size", 4096), LONG("ContainerBlockSize", 4096), STR("IOUserClientClass", "AppleAPFSUserClient"), {"IOAPFSPreBootDevice", ARRAY, 1, .item = &(const Property)STR(nullptr, "Preboot@2")},
    }},
    [SYSTEM_VOLUME] = VOLUME("Macintosh HD", "1", 5, "3E1E5D0C-27A3-4B0E-9C55-476F6C640011", "System", 1, GROUP),
    [BOOT_VOLUME] = VOLUME("Preboot", "2", 6, "3E1E5D0C-27A3-4B0E-9C55-476F6C640012", "Preboot", 16, "00000000-0000-0000-0000-000000000000"),
    [USER_VOLUME] = VOLUME("Data", "5", 9, GROUP, "Data", 64, GROUP),
    [POINTER] = {"GoldenGatePointer", "IOHIDEventDriver:IOHIDEventService:IOService:IORegistryEntry:OSObject", PLATFORM, false, {
        HID_SERVICE(1, 2, "GoldenGate Pointer"),
        STR("HIDPointerAccelerationType", "HIDMouseAcceleration"), STR("HIDScrollAccelerationType", "HIDMouseScrollAcceleration"), LONG("HIDPointerResolution", 400 << 16), LONG("HIDScrollResolution", 9 << 16),
    }},
    [KEYBOARD] = {"GoldenGateKeyboard", "IOHIDEventDriver:IOHIDEventService:IOService:IORegistryEntry:OSObject", PLATFORM, false, {HID_SERVICE(1, 6, "GoldenGate Keyboard")}},
    [KEYSTORE] = {"AppleKeyStore", "AppleKeyStore:IOService:IORegistryEntry:OSObject", RESOURCES},
    [LIFS] = {"com_apple_filesystems_lifs", "com_apple_filesystems_lifs:IOService:IORegistryEntry:OSObject", RESOURCES, false, {STR("IOUserClientClass", "AppleLIFSUserClient")}},
    [BLUETOOTH] = {"IOBluetoothHCIController", "IOBluetoothHCIController:IOService:IORegistryEntry:OSObject", RESOURCES, false, {
        STR("IOClass", "IOBluetoothHCIController"),
        STR("IOMatchCategory", "IOBluetoothHCIController"),
        STR("IOProviderClass", "IOResources"),
        STR("CFBundleIdentifier", "com.apple.iokit.IOBluetoothFamily"),
        {"BluetoothTransportConnected", FLAG, 1},
        {"Built-In", FLAG, 1},
    }},
};
static_assert(NODES <= countof(K->io_node));

u64 hid_entry(u32 device) { return ENTRY + POINTER + device; }

typedef struct {
    u32 n, at;
    u8 node[NODES];
} Iterator;

static Port *node_port(u32 i)
{
    if (!K->io_node[i]) K->io_node[i] = port_new(PORT_IOENTRY, i);
    return K->io_node[i];
}

static bool conforms(const char *classes, const char *name)
{
    for (size_t n = strlen(name); classes; classes = strchr(classes, ':')) {
        classes += *classes == ':';
        if (!strncmp(classes, name, n) && (!classes[n] || classes[n] == ':')) return true;
    }
    return false;
}

static const char *text(const Call *c, u32 *off)
{
    const u8 *p = c->in + *off;
    if (c->end - p < 8) return nullptr;
    u32 n = rd32(p + 4);
    if (!n || n > (u64)(c->end - p - 8) || p[7 + n]) return nullptr;
    *off += 8 + ((n + 3) & ~3u);
    return (const char *)p + 8;
}

static void put_text(Call *c, const char *s, size_t n)
{
    char buf[512] = {};
    memcpy(buf, s, n);
    put32(c, 0);
    put32(c, (u32)n + 1);
    put(c, buf, (u32)n + 1);
}

static const u8 *skip(const u8 *p, const u8 *end)
{
    if (!p || end - p < 4) return nullptr;
    u32 key = rd32(p), type = key >> 24 & 0x7F, n = key & 0xFFFFFF;
    p += 4;
    if (type == DICTIONARY || type == ARRAY || type == SET) {
        for (u32 i = type == DICTIONARY ? n * 2 : n; i && p; i--) p = skip(p, end);
        return p;
    }
    u64 size = type == NUMBER ? 8 : type == SYMBOL || type == CHARS || type == DATA ? (n + 3ull) & ~3ull : 0;
    return size > (u64)(end - p) ? nullptr : p + size;
}

static bool same(const u8 *value, const char *s)
{
    u32 key = rd32(value), type = key >> 24 & 0x7F, n = key & 0xFFFFFF;
    size_t len = strlen(s);
    return (type == CHARS || type == SYMBOL) && strnlen((const char *)value + 4, n) == len && !memcmp(value + 4, s, len);
}

static bool has(u32 node, const u8 *name, const u8 *value)
{
    for (const Property *v = NODE[node].property; v < NODE[node].property + countof(NODE[node].property) && v->name; v++)
        if (same(name, v->name)) return v->type == CHARS ? same(value, v->text) : v->type == NUMBER ? (rd32(value) >> 24 & 0x7F) == NUMBER && rd64(value + 4) == v->number : v->type == FLAG && rd32(value) << 1 == (FLAG << 24 | v->size) << 1;
    return false;
}

static bool has_all(u32 node, const u8 *p, const u8 *end)
{
    u32 key = rd32(p), type = key >> 24 & 0x7F, n = key & 0xFFFFFF;
    p += 4;
    for (u32 i = 0; i < n; i++) {
        const u8 *value = type == DICTIONARY ? skip(p, end) : p;
        if (type == DICTIONARY && !has(node, p, value)) return false;
        if (type == ARRAY && has_all(node, p, end)) return true;
        p = skip(value, end);
    }
    return type == DICTIONARY;
}

static bool matches(u32 node, const u8 *p, const u8 *end)
{
    u32 count = rd32(p + 4) & 0xFFFFFF;
    p += 8;
    for (u32 i = 0; i < count; i++) {
        const u8 *value = skip(p, end), *next = skip(value, end);
        if (!next) return false;
        char class[128] = {};
        if (same(p, "IOProviderClass")) {
            memcpy(class, value + 4, min(rd32(value) & 0xFFFFFF, sizeof class - 1));
            if (!conforms(NODE[node].classes, class)) return false;
        } else if (same(p, "IONameMatch")) {
            if (!same(value, NODE[node].name)) return false;
        } else if (same(p, "IORegistryEntryID")) {
            if (rd64(value + 4) != ENTRY + node) return false;
        } else if (same(p, "IOPropertyMatch")) {
            if (!has_all(node, value, end)) return false;
        } else if (!has(node, p, value)) {
            if (trace) tracef("[%u] IOKit match key %.40s\n", task->pid, (const char *)p + 4);
            return false;
        }
        p = next;
    }
    return count;
}

static const u8 *table(const Call *c, u32 off, const u8 **end)
{
    const u8 *p = c->in + off + 4;
    if (c->end - p < 8) return nullptr;
    u32 n = rd32(p - 4);
    *end = p + n;
    return n < 8 || n > (u64)(c->end - p) || rd32(p) != 0xD3 || (rd32(p + 4) >> 24 & 0x7F) != DICTIONARY ? nullptr : p;
}

static Iterator find(const Call *c, u32 off)
{
    Iterator it = {};
    const u8 *end, *p = table(c, off, &end);
    for (u32 i = PLATFORM; p && i < NODES; i++)
        if (matches(i, p, end)) it.node[it.n++] = (u8)i;
    return it;
}

static void put_iterator(Call *c, const Iterator *it)
{
    Iterator *o = kalloc(sizeof *o);
    *o = *it;
    put_port(c, port_new(PORT_IOITER, (u64)o));
}

static bool below(u32 node, u32 top)
{
    while (node != top && node) node = NODE[node].parent;
    return node == top;
}

static Iterator children(u32 top, bool tree, u32 options)
{
    Iterator it = {};
    if (options & PARENTS) {
        for (u32 i = top; i; i = NODE[i].parent) {
            it.node[it.n++] = (u8)NODE[i].parent;
            if (!(options & RECURSIVE)) break;
        }
        return it;
    }
    for (u32 i = 1; i < NODES; i++)
        if (i != top && (NODE[i].tree || !tree) && (options & RECURSIVE ? below(i, top) : NODE[i].parent == top)) it.node[it.n++] = (u8)i;
    return it;
}

static u8 *add(u8 *p, u32 type, const void *data, u32 n, u32 end)
{
    u32 key = type << 24 | n | end;
    memcpy(p, &key, 4);
    memset(p + 4 + (n & ~3u), 0, 4);
    memcpy(p + 4, data, n);
    return p + 4 + ((n + 3) & ~3u);
}

static u8 *add_value(u8 *p, const Property *v, u32 end)
{
    if (v->type == DICTIONARY || v->type == ARRAY) {
        u32 n = v->size, head = v->type << 24 | n | end;
        memcpy(p, &head, 4);
        p += 4;
        for (u32 i = 0; i < n; i++) {
            const Property number = LONG(nullptr, v->number), *item = v->item ? &v->item[i] : &number;
            if (item->name) p = add(p, SYMBOL, item->name, (u32)strlen(item->name) + 1, 0);
            p = add_value(p, item, i == n - 1 ? END : 0);
        }
        return p;
    }
    if (v->type == CHARS || v->type == DATA) return add(p, v->type, v->text, v->size, end);
    u32 key = v->type << 24 | v->size | end;
    memcpy(p, &key, 4);
    if (v->type == FLAG) return p + 4;
    memcpy(p + 4, &v->number, 8);
    return p + 12;
}

static const Property *property(u32 node, const char *name)
{
    for (u32 i = 0; i < countof(NODE[node].property) && NODE[node].property[i].name; i++)
        if (!strcmp(NODE[node].property[i].name, name)) return &NODE[node].property[i];
    return nullptr;
}

static u32 reply(Call *c, const u8 *from, const u8 *to, u64 buf, u64 room, bool sized)
{
    u64 n = (u64)(to - from);
    bool fits = sized && buf && n <= room;
    if (fits) {
        memcpy((void *)buf, from, n);
    } else {
        c->data = kalloc(n);
        c->data_size = (u32)n;
        memcpy(c->data, from, n);
    }
    c->ool = true;
    if (sized) put64(c, fits ? n : 0);
    return 0;
}

static u32 from_path(Call *c, const char *path)
{
    const char *rest = path ? strchr(path, ':') : nullptr;
    if (!rest) return BAD_ARGUMENT;
    if (!strcmp(path, "IOPower:/IOPowerConnection/IOPMrootDomain")) {
        put_port(c, node_port(POWER));
        return 0;
    }
    bool tree = !strncmp(path, "IODeviceTree:", 13);
    u32 at = tree ? PLATFORM : ROOT;
    for (rest++; *rest == '/' && rest[1];) {
        size_t n = strcspn(++rest, "/");
        Iterator it = children(at, tree, 0);
        u32 i = 0;
        while (i < it.n && (strlen(NODE[it.node[i]].name) != n || strncmp(NODE[it.node[i]].name, rest, n))) i++;
        if (i == it.n) {
            put_port(c, nullptr);
            return 0;
        }
        at = it.node[i];
        rest += n;
    }
    put_port(c, node_port(at));
    return 0;
}

static u32 main_call(Call *c, u32 id)
{
    u32 off = 0;
    Iterator it;
    switch (id) {
    case 2806:
        if (!text(c, &off)) return BAD_ARGUMENT;
        it = children(ROOT, false, arg32(c, off));
        put_iterator(c, &it);
        return 0;
    case 2809: return from_path(c, text(c, &off));
    case 2827: put_port(c, node_port(ROOT)); return 0;
    case 2861: put_text(c, "__kernel__", 10); return 0;
    case 2877: put64(c, 20190926); return 0;
    case 2880:
        it = find(c, 0);
        if (!it.n) return NOT_FOUND;
        put_port(c, node_port(it.node[0]));
        return 0;
    case 2881: case 2884: {
        const char *type = id == 2884 ? text(c, &off) : "";
        if (!type) return BAD_ARGUMENT;
        it = find(c, off);
        if (!strcmp(type, "IOServiceTerminate")) it.n = 0;
        put_iterator(c, &it);
        return 0;
    }
    }
    return MIG_BAD_ID;
}

static u32 entry_call(Call *c, u32 node, u32 id)
{
    u8 buf[4096] = {0xD3}, *p = buf + 4;
    u32 off = 0;
    const char *classes = NODE[node].classes, *plane, *name;
    Iterator it;
    switch (id) {
    case 2800: put_text(c, classes, strcspn(classes, ":")); return 0;
    case 2801:
        if (!(name = text(c, &off))) return BAD_ARGUMENT;
        put32(c, conforms(classes, name));
        return 0;
    case 2810: case 2843: put_text(c, NODE[node].name, strlen(NODE[node].name)); return 0;
    case 2812: {
        if (!(name = text(c, &off))) return BAD_ARGUMENT;
        const Property *v = property(node, name);
        if (!v) return NOT_FOUND;
        const void *from = v->type == NUMBER ? (const void *)&v->number : v->text;
        u32 n = v->type == NUMBER ? v->size / 8 : v->type == CHARS ? v->size + 1 : v->size;
        if (v->type != NUMBER && v->type != CHARS && v->type != DATA) return BAD_ARGUMENT;
        if (n > arg32(c, off)) return (u32)0xE00002DB;
        put32(c, n);
        put(c, from, n);
        return 0;
    }
    case 2813: case 2814: case 2833:
        if (!(plane = text(c, &off))) return BAD_ARGUMENT;
        it = children(node, !strcmp(plane, "IODeviceTree"), id == 2833 ? arg32(c, off) : id == 2814 ? PARENTS : 0);
        put_iterator(c, &it);
        return 0;
    case 2826: {
        if (!(plane = text(c, &off))) return BAD_ARGUMENT;
        char path[256], tail[256] = "";
        for (u32 i = node; i != ROOT && !(NODE[node].tree && i == PLATFORM && !strcmp(plane, "IODeviceTree")); i = NODE[i].parent) {
            snprintf(path, sizeof path, "/%s%s", NODE[i].name, tail);
            memcpy(tail, path, sizeof tail);
        }
        int n = snprintf(path, sizeof path, "%s:%s", plane, *tail ? tail : "/");
        put_text(c, path, (size_t)n);
        return 0;
    }
    case 2828: put32(c, node == HID || node == POINTER || node == KEYBOARD ? 0 : UNSUPPORTED); return 0;
    case 2829:
        if (!(plane = text(c, &off))) return BAD_ARGUMENT;
        put32(c, strcmp(plane, "IODeviceTree") ? !strcmp(plane, "IOService") : NODE[node].tree);
        return 0;
    case 2831: put32(c, 0); return 0;
    case 2832: return 0;
    case 2869:
        it = (Iterator){};
        put_iterator(c, &it);
        return 0;
    case 2854: return NOT_FOUND;
    case 2856: put64(c, 0x1E), put32(c, 0), put64(c, 0); return 0;
    case 2862:
        put_port(c, node == SURFACE ? surface_connect() : port_new(PORT_IOCONNECT, node));
        put32(c, 0);
        return 0;
    case 2871: put64(c, ENTRY + node); return 0;
    case 2882: {
        const u8 *end, *t = table(c, 0, &end);
        if (!t) return BAD_ARGUMENT;
        put32(c, matches(node, t, end));
        return 0;
    }
    case 2878: case 2888: {
        u32 n = 0;
        while (n < countof(NODE[node].property) && NODE[node].property[n].name) n++;
        p = add_value(p, &(Property){.type = DICTIONARY, .size = n, .item = NODE[node].property}, END);
        return id == 2888 ? reply(c, buf, p, arg64(c, 0), arg64(c, 8), true) : reply(c, buf, p, 0, 0, false);
    }
    case 2879: case 2889: {
        if (!(plane = text(c, &off)) || !(name = text(c, &off))) return BAD_ARGUMENT;
        u32 options = arg32(c, off);
        const Property *v = property(node, name);
        if (!v && options & RECURSIVE) {
            it = children(node, !strcmp(plane, "IODeviceTree"), options);
            for (u32 i = 0; i < it.n && !v; i++) v = property(it.node[i], name);
        }
        if (!v) {
            if (trace) tracef("[%u] IOKit %s has no %s\n", task->pid, NODE[node].name, name);
            return NOT_FOUND;
        }
        p = add_value(p, v, END);
        return id == 2889 ? reply(c, buf, p, arg64(c, off + 4), arg64(c, off + 12), true) : reply(c, buf, p, 0, 0, false);
    }
    }
    return MIG_BAD_ID;
}

static u32 iterator_call(Call *c, Iterator *it, u32 id)
{
    switch (id) {
    case 2800: put_text(c, "IOUserIterator", 14); return 0;
    case 2802:
        if (it->at == it->n) return NO_DEVICE;
        put_port(c, node_port(it->node[it->at++]));
        return 0;
    case 2803: it->at = 0; return 0;
    case 2834: put32(c, 1); return 0;
    }
    return MIG_BAD_ID;
}

static u32 map_hid(Call *c)
{
    constexpr u32 SIZE = 0x8000;
    u64 at = arg64(c, 4);
    if (!K->hid_memory) K->hid_memory = memory_new(0, SIZE);
    u32 err = map_memory(&at, SIZE, arg32(c, 20) & 1, 3, K->hid_memory, 0, false);
    if (err) return err;
    const u32 offsets[] = {16, 0x4000};
    memcpy((void *)at, offsets, sizeof offsets);
    put64(c, at), put64(c, SIZE);
    return 0;
}

static u32 hid_call(Call *c, u32 id)
{
    enum { MEMORY = 2863, METHOD = 2865, NOTIFY = 2867 };
    if (id == MEMORY) return map_hid(c);
    if (id == METHOD) {
        tracef("[%u] IOHIDSystem method %u (%llu, %llu)\n", task->pid, arg32(c, 0), arg64(c, 8), arg64(c, 16));
        put32(c, 0), put32(c, 0), put64(c, 0);
        return 0;
    }
    return id == NOTIFY ? 0 : MIG_BAD_ID;
}

static const struct {
    const char *name;
    u32 role;
} SLICES[] = {{"disk1s1", 1}, {"disk1s2", 16}, {}, {}, {"disk1s5", 64}};

typedef struct {
    u32 slice, size;
    u8 id[16], data[512];
} Record;

enum { MAX_RECORDS = 32 };

static u32 records_load(Record *r)
{
    i32 err;
    DWORD got = 0;
    HANDLE h = vfs_open("/private/var/db/unlock.records", GENERIC_READ | SYNCHRONIZE, FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT, 0, &err);
    if (!h) return 0;
    bool read = ReadFile(h, r, MAX_RECORDS * sizeof *r, &got, nullptr);
    NtClose(h);
    return read ? got / sizeof *r : 0;
}

static u32 records_save(Record *r, u32 n)
{
    i32 err;
    DWORD put;
    HANDLE h = vfs_open("/private/var/db/unlock.records", GENERIC_WRITE | SYNCHRONIZE, FILE_OVERWRITE_IF, FILE_SYNCHRONOUS_IO_NONALERT, S_REG | 0600, &err);
    if (!h) return 0xC000 | err;
    bool written = WriteFile(h, r, n * sizeof *r, &put, nullptr);
    NtClose(h);
    return written ? 0 : 0xC000 | EIO;
}

static u32 unlock_record(u32 id, u32 slice, const u8 *in, u64 n, u8 *out, u64 want, u64 *room)
{
    enum { GET = 13, LIST, SET = 16, REMOVE, COUNT = 55, KEY = 3, NO_ENTRY = 0xC000 | ENOENT };
    if (task->cred.euid && id != LIST && id != COUNT) return NOT_PRIVILEGED;
    if ((id == SET && n < 0x48) || ((id == GET || id == REMOVE) && n < 0x18)) return BAD_ARGUMENT;
    static Record r[MAX_RECORDS];
    u32 count = records_load(r), i = 0, found = 0;
    if (id == COUNT || id == LIST) {
        if (want < 8) return BAD_ARGUMENT;
        for (; i < count; i++) {
            if (r[i].slice != slice) continue;
            if (id == LIST && want >= 24 + found * 16) memcpy(out + 8 + found * 16, r[i].id, 16);
            found++;
        }
        if (id == LIST && want < 8 + found * 16) found = (u32)((want - 8) / 16);
        memcpy(out, &(u64){found}, 8);
        *room = id == LIST ? 8 + found * 16 : 8;
        return 0;
    }
    const u8 *uuid = in + (id == SET ? 8 : 4);
    while (i < count && (r[i].slice != slice || memcmp(r[i].id, uuid, 16))) i++;
    if (id == SET) {
        u64 size = rd64(in + 0x20);
        if (rd32(in + 4) != 1 || rd32(in + 0x28) || !size || size > sizeof r->data) return BAD_ARGUMENT;
        if (i == MAX_RECORDS) return 0xC000 | ENOSPC;
        r[i] = (Record){.slice = slice, .size = (u32)size};
        memcpy(r[i].id, uuid, 16);
        memcpy(r[i].data, (const u8 *)rd64(in + 0x18), size);
        return records_save(r, max(count, i + 1));
    }
    if (i == count || (in[0x14] | in[0x15] << 8) != KEY) return NO_ENTRY;
    if (id == REMOVE) {
        r[i] = r[count - 1];
        return records_save(r, count - 1);
    }
    if (want < 8 + r[i].size) return BAD_ARGUMENT;
    memcpy(out, &(u64){r[i].size}, 8);
    memcpy(out + 8, r[i].data, r[i].size);
    *room = 8 + sizeof r->data < want ? 8 + sizeof r->data : want;
    return 0;
}

static u32 container(void *, u32 id, const u64 *, u32, const u8 *in, u64 n, u8 *out, u64 *room, u64 *, u32 *nresult)
{
    enum { SPACE = 6, VOLUME_SPACE, RECORD_GET = 13, RECORD_LIST, RECORD_SET = 16, RECORD_REMOVE, CRYPTO, KEY_STATE, RECORD_COUNT = 55, PROGRESS = 4 };
    u32 slice = n >= 4 ? rd32(in) : 0;
    u64 want = *room, space = disk_free();
    *room = *nresult = 0;
    if (id == SPACE) {
        if (want < 48) return BAD_ARGUMENT;
        memset(out, 0, *room = want);
        memcpy(out + 8, &(u64){4096}, 8);
        memcpy(out + 32, (u64[]){DISK_SIZE / 4096, space / 4096}, 16);
        return 0;
    }
    bool record = id == RECORD_GET || id == RECORD_LIST || id == RECORD_SET || id == RECORD_REMOVE || id == RECORD_COUNT;
    if (id != VOLUME_SPACE && id != CRYPTO && id != KEY_STATE && !record) {
        tracef("container method %u\n", id);
        return UNSUPPORTED;
    }
    if (slice >= countof(SLICES) || !SLICES[slice].name) return NO_DEVICE;
    if (record) return unlock_record(id, slice, in, n, out, want, room);
    if (id == KEY_STATE) return 0xC000 | EINVAL;
    if (id == CRYPTO && (n < 8 || rd32(in + 4) != PROGRESS)) return 0xC000 | EINVAL;
    u64 answer[4] = {};
    if (id == VOLUME_SPACE) answer[0] = DISK_SIZE, answer[1] = slice == 4 ? DISK_SIZE - space : 0;
    *room = id == VOLUME_SPACE ? 16 : 32;
    if (want < *room) return BAD_ARGUMENT;
    memcpy(out, answer, *room);
    return 0;
}

static u32 container_info(Call *c)
{
    enum { ALL = 8, ONE = 65 };
    u32 id = arg32(c, 0), at = 8 + arg32(c, 4) * 8, slice = arg32(c, at) == 4 ? arg32(c, at + 4) : 0;
    u64 space = disk_free();
    char text[4096];
    u32 n = 0;
    if (id != ALL && id != ONE) {
        tracef("container query %u\n", id);
        return UNSUPPORTED;
    }
    if (id == ONE && (slice >= countof(SLICES) || !SLICES[slice].name)) return NO_DEVICE;
#define KEY(name, value) n += (u32)snprintf(text + n, sizeof text - n, "<key>%s</key><integer size=\"64\">%llu</integer>", name, (u64)(value))
    n = (u32)sprintf(text, "<dict>");
    if (id == ALL) {
        n += (u32)sprintf(text + n, "<key>disk1</key><dict>");
        KEY("blksize", 4096), KEY("size", DISK_SIZE), KEY("free", space), KEY("used", DISK_SIZE - space), KEY("reserve", 0), KEY("Max volume count", 100), KEY("Volume count", 3);
        n += (u32)sprintf(text + n, "</dict>");
    }
    for (u32 i = 0; i < countof(SLICES); i++) {
        if (!SLICES[i].name || (id == ONE && i != slice)) continue;
        if (id == ALL) n += (u32)sprintf(text + n, "<key>%s</key><dict>", SLICES[i].name);
        KEY("Role", SLICES[i].role), KEY("fs_size", DISK_SIZE), KEY("fs_free", space), KEY("fs_used", i == 4 ? DISK_SIZE - space : 0), KEY("fs_quota", 0), KEY("fs_reserve", 0);
        if (id == ALL) n += (u32)sprintf(text + n, "</dict>");
    }
#undef KEY
    n += (u32)sprintf(text + n, "</dict>") + 1;
    put32(c, 0), put32(c, 0);
    return reply(c, (u8 *)text, (u8 *)text + n, 0, 0, false);
}

static u32 map_events(Call *c)
{
    u64 at = vm_map(0, PAGE, PROT_R | PROT_W, 0, nullptr, 0, 0, 0);
    if (!at) return NO_MEMORY;
    vm_touch((void *)at, PAGE);
    *(u32 *)at = PAGE - 12;
    put64(c, at), put64(c, PAGE);
    return 0;
}

static u32 bluetooth(void *, u32 id, const u64 *scalar, u32 ns, const u8 *, u64 n, u8 *, u64 *room, u64 *, u32 *nresult)
{
    tracef("bluetooth method %u scalars %u (%llx) input %llu output %llu\n", id, ns, ns ? scalar[0] : 0, n, *room);
    *room = *nresult = 0;
    return UNSUPPORTED;
}

static u32 lifs(void *, u32 id, const u64 *, u32, const u8 *, u64, u8 *, u64 *room, u64 *, u32 *nresult)
{
    enum { SET_DOMAIN = 1 };
    *room = *nresult = 0;
    if (id == SET_DOMAIN) return 0;
    tracef("lifs method %u\n", id);
    return UNSUPPORTED;
}

void iterator_free(Port *p) { kfree((void *)p->object, sizeof(Iterator)); }

u32 iokit_call(Call *c, Port *p, u32 id)
{
    if (p->kind == PORT_IOMAIN) return main_call(c, id);
    if (p->kind == PORT_IOENTRY) return entry_call(c, (u32)p->object, id);
    if (p->kind == PORT_IOITER) return iterator_call(c, (Iterator *)p->object, id);
    if (id == 2816) return 0;
    if (id == 2821 && p->kind == PORT_IOCONNECT) {
        put32(c, 0);
        return 0;
    }
    if (id == 2817 && p->kind == PORT_IOCONNECT) {
        put_port(c, node_port((u32)p->object));
        return 0;
    }
    if (p->kind == PORT_IOCONNECT && p->object == HID) return hid_call(c, id);
    if (p->kind == PORT_IOCONNECT && (p->object == POINTER || p->object == KEYBOARD)) return hid_device(c, (u32)p->object - POINTER, id);
    if (id == 2865 && p->kind == PORT_SURFACES) return surface_call(c, p);
    if (id == 2865 && p->kind == PORT_IOCONNECT && p->object == KEYSTORE) return method_call(c, key_store, nullptr);
    if (p->kind == PORT_IOCONNECT && p->object == CONTAINER && (id == 2865 || id == 2872)) return id == 2865 ? method_call(c, container, nullptr) : container_info(c);
    if (p->kind == PORT_IOCONNECT && p->object == BLUETOOTH && id == 2863) return map_events(c);
    if (p->kind == PORT_IOCONNECT && p->object == BLUETOOTH && id >= 2865 && id <= 2867) {
        if (id == 2867) return 0;
        if (id == 2866) c->in += 4 + arg32(c, 0) * 8;
        return method_call(c, bluetooth, nullptr);
    }
    if (p->kind == PORT_IOCONNECT && p->object == LIFS && (id == 2865 || id == 2867)) return id == 2865 ? method_call(c, lifs, nullptr) : 0;
    if (id == 2865) tracef("[%u] IOKit %s method %u\n", task->pid, NODE[p->object].name, arg32(c, 0));
    return id == 2865 ? UNSUPPORTED : MIG_BAD_ID;
}
