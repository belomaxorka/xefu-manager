/* Only profile data is fetched. The application and loader never self-update. */
#include "update.h"
#include "cJSON.h"
#include <sys/select.h>
#include <curl/curl.h>
#include <mbedtls/sha1.h>
#ifdef __XSDK__
#include <xsdk/net.h>
#include <xsdk/log.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define API "https://api.github.com/repos/Goatman13/xefu/"
#define RAW "https://raw.githubusercontent.com/Goatman13/xefu/"
#define MANAGED "managed.txt"
#define PENDING "pending.txt"
#define BYTES 136
#define LIMIT 1024
#define MAX_JSON (1024 * 1024)
#define PATH_LEN 256

typedef struct {
    char name[30];            /* 8 hex, optional _ and 16 hex, .bin */
    char old[41], pending[41], next[41];
    unsigned char before[BYTES], after[BYTES];
    int install, exists;
} Profile;

typedef struct {
    Profile *items;
    int count, changes, kept, recovery;
    CURL *curl;
    char error[CURL_ERROR_SIZE];
    const char *compat;
    void (*progress)(const char *, int, int);
    char *status;
    size_t cap;
} Update;

static int fail(Update *u, const char *message)
{
    snprintf(u->status, u->cap, "%s", message);
    return -1;
}

static void report(Update *u, const char *message, int current, int total)
{
    if (u->progress)
        u->progress(message, current, total);
}

static int valid_name(const char *name)
{
    const char *digits = "0123456789ABCDEFabcdef";
    if (strspn(name, digits) != 8)
        return 0;
    if (name[8] == '_')
        return strspn(name + 9, digits) == 16 && !strcmp(name + 25, ".bin");
    return !strcmp(name + 8, ".bin");
}

static int valid_sha(const char *sha)
{
    return sha && strlen(sha) == 40 && strspn(sha, "0123456789abcdef") == 40;
}

/* FATX is case insensitive. Reject duplicates even on a case-sensitive host. */
static Profile *record(Update *u, const char *name)
{
    for (int i = 0; i < u->count; i++) {
        const char *other = u->items[i].name;
        size_t k = 0;
        while (name[k] && ((name[k] ^ other[k]) & ~32) == 0)
            k++;
        if (!name[k] && !other[k])
            return &u->items[i];
    }
    if (u->count == LIMIT)
        return NULL;
    Profile *p = &u->items[u->count++];
    strcpy(p->name, name);
    return p;
}

static int read_list(Update *u, const char *path, int pending)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return pending && errno == ENOENT ? 0 : -1;
    char line[80];
    int count = 0, ok = 1;
    while (fgets(line, sizeof(line), f)) {
        size_t n = strlen(line);
        if (n < 54 || line[n - 1] != '\n' || line[40] != ' ') {
            ok = 0;
            break;
        }
        line[n - 1] = line[40] = 0;
        if (!valid_sha(line) || !valid_name(line + 41)) {
            ok = 0;
            break;
        }
        Profile *p = record(u, line + 41);
        if (!p || (pending ? p->pending[0] : p->old[0])) {
            ok = 0;
            break;
        }
        strcpy(pending ? p->pending : p->old, line);
        count++;
    }
    if (ferror(f) || !feof(f))
        ok = 0;
    if (fclose(f) || !count || !ok)
        return -1;
    u->recovery = pending;
    return 0;
}

typedef struct {
    unsigned char *data;
    size_t length, max;
} Buffer;

static size_t receive(char *src, size_t size, size_t count, void *arg)
{
    Buffer *b = arg;
    if (!size || count > (b->max - b->length) / size)
        return 0;
    size_t n = size * count;
    memcpy(b->data + b->length, src, n);
    b->length += n;
    return n;
}

static int start_network(Update *u)
{
#ifdef __XSDK__
    struct in_addr addr;
    int net = EAGAIN;
    for (int i = 0; i < 10 && net == EAGAIN; i++) {
        net = xsdk_net_address(&addr);
        if (net == EAGAIN)
            sleep(1);
    }
    if (net)
        return fail(u, "Network unavailable. Check your connection.");
#endif
    CURL *c = u->curl = curl_easy_init();
    if (!c || curl_easy_setopt(c, CURLOPT_ERRORBUFFER, u->error) ||
        curl_easy_setopt(c, CURLOPT_CAINFO, "cacert.pem") ||
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 1L) ||
        curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 2L) ||
        curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "https") ||
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 0L) ||
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L) ||
        curl_easy_setopt(c, CURLOPT_IPRESOLVE, CURL_IPRESOLVE_V4) ||
        curl_easy_setopt(c, CURLOPT_USERAGENT, "XeFu-Profile-Updater/1.0") ||
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT_MS, 15000L) ||
        curl_easy_setopt(c, CURLOPT_TIMEOUT_MS, 30000L) ||
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 10L) ||
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L) ||
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, receive))
        return fail(u, "Could not initialize HTTPS.");
    return 0;
}

static int fetch(Update *u, const char *url, Buffer *b)
{
    if (curl_easy_setopt(u->curl, CURLOPT_URL, url) ||
        curl_easy_setopt(u->curl, CURLOPT_WRITEDATA, b))
        return fail(u, "Could not prepare HTTPS request.");
    CURLcode rc = CURLE_OK;
    const size_t initial=b->length;
    for (int attempt=0;attempt<3;attempt++) {
        u->error[0]=0;
        b->length=initial;
        rc=curl_easy_perform(u->curl);
#ifdef __XSDK__
        if (rc!=CURLE_OK)
            xsdk_log_write("GitHub HTTPS attempt %d curl=%d %s %.160s",attempt+1,(int)rc,
                           curl_easy_strerror(rc),u->error);
#endif
        if ((rc!=CURLE_COULDNT_CONNECT && rc!=CURLE_COULDNT_RESOLVE_HOST) || attempt==2) break;
        sleep(1U<<attempt);
    }
    long code = 0;
    curl_easy_getinfo(u->curl, CURLINFO_RESPONSE_CODE, &code);
    if (code == 403 || code == 429)
        return fail(u, "GitHub refused the request. Try again later.");
    if (rc == CURLE_SSL_CACERT_BADFILE)
        return fail(u, "Cannot read cacert.pem. Check the app folder.");
    if (rc == CURLE_PEER_FAILED_VERIFICATION)
        return fail(u, "TLS certificate error. Check date and time.");
    if (rc != CURLE_OK || code != 200) {
        snprintf(u->status, u->cap, "GitHub request failed (curl %d, HTTP %ld).", (int)rc, code);
        return -1;
    }
    return 0;
}

static cJSON *get_json(Update *u, const char *url)
{
    Buffer b = { malloc(MAX_JSON + 1), 0, MAX_JSON };
    cJSON *root = NULL;
    if (!b.data) {
        fail(u, "Not enough memory to read GitHub data.");
    } else if (!fetch(u, url, &b)) {
        b.data[b.length] = 0;
        if (!memchr(b.data, 0, b.length) && !strstr((char *)b.data, "\\u0000"))
            root = cJSON_ParseWithOpts((char *)b.data, NULL, 1);
        if (!root)
            fail(u, "Invalid JSON response from GitHub.");
    }
    free(b.data);
    return root;
}

static const char *field(const cJSON *obj, const char *key)
{
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj, key));
    return s ? s : "";
}

static int catalogue(Update *u, char commit[41])
{
    report(u, "Checking GitHub for profile updates", 0, 2);
    cJSON *root = get_json(u, API "commits?path=Configs&sha=main&per_page=1");
    if (!root)
        return -1;
    const char *sha = field(cJSON_GetArrayItem(root, 0), "sha");
    int valid = cJSON_IsArray(root) && cJSON_GetArraySize(root) == 1 && valid_sha(sha);
    if (valid)
        strcpy(commit, sha);
    cJSON_Delete(root);
    if (!valid)
        return fail(u, "No valid Configs commit found on GitHub.");

    report(u, "Reading file names and Git hashes", 1, 2);
    char url[196];
    snprintf(url, sizeof(url), API "git/trees/%s?recursive=1", commit);
    root = get_json(u, url);
    if (!root)
        return -1;
    cJSON *tree = cJSON_GetObjectItemCaseSensitive(root, "tree");
    valid = cJSON_IsArray(tree) && !strcmp(field(root, "sha"), commit) &&
            cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(root, "truncated"));
    int count = 0;
    const cJSON *entry;
    cJSON_ArrayForEach(entry, tree) {
        const char *path = field(entry, "path");
        if (strncmp(path, "Configs/", 8) || !valid_name(path + 8))
            continue;  /* Includes docs, manual variants and non-profile files. */
        const char *hash = field(entry, "sha");
        cJSON *size = cJSON_GetObjectItemCaseSensitive(entry, "size");
        Profile *p = record(u, path + 8);
        if (!p || p->next[0] || !valid_sha(hash) || strcmp(field(entry, "type"), "blob") ||
            strcmp(field(entry, "mode"), "100644") || !cJSON_IsNumber(size) ||
            size->valuedouble != BYTES) {
            valid = 0;
            break;
        }
        strcpy(p->name, path + 8);
        strcpy(p->next, hash);
        count++;
    }
    cJSON_Delete(root);
    if (!valid || !count)
        return fail(u, "Invalid or incomplete GitHub profile list.");
    return 0;
}

/* Git blob ID includes the object header, including the terminating NUL. */
static int blob(const unsigned char data[BYTES], char hex[41])
{
    unsigned char input[9 + BYTES] = "blob 136", hash[20];
    memcpy(input + 9, data, BYTES);
    if (mbedtls_sha1(input, sizeof(input), hash))
        return -1;
    const char digits[] = "0123456789abcdef";
    for (int i = 0; i < 20; i++) {
        hex[2*i] = digits[hash[i] >> 4];
        hex[2*i+1] = digits[hash[i] & 15];
    }
    hex[40] = 0;
    return 0;
}

static void profile_path(Update *u, Profile *p, char path[PATH_LEN])
{
    snprintf(path, PATH_LEN, "%s/Configs/%s", u->compat, p->name);
}

/* Return 0 for absent, 1 for a binary profile, 2 for other local data. */
static int local(const char *path, unsigned char data[BYTES])
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return errno == ENOENT ? 0 : -1;
    size_t n = fread(data, 1, BYTES, f);
    int extra = fgetc(f);
    int error = ferror(f);
    if (fclose(f) || error)
        return -1;
    return n == BYTES && extra == EOF ? 1 : 2;
}

static int plan(Update *u)
{
    char path[PATH_LEN], id[41];
    for (int i = 0; i < u->count; i++) {
        Profile *p = &u->items[i];
        if (!p->next[0] && !p->pending[0])
            continue;
        report(u, "Checking local profiles", i + 1, u->count);
        profile_path(u, p, path);
        int state = local(path, p->before);
        if (state < 0 || (state == 1 && blob(p->before, id)))
            return fail(u, "Cannot verify a local profile. Update stopped.");
        /* A pending entry is adopted only if its bytes reached the final name. */
        if (state == 1 && !strcmp(id, p->pending))
            strcpy(p->old, id);
        if (!p->next[0])
            continue;
        if (state == 2 || (state == 1 && strcmp(id, p->old))) {
            u->kept++;
            continue;
        }
        if (state == 1 && !strcmp(id, p->next))
            continue;
        p->exists = state;
        p->install = 1;
        u->changes++;
    }
    return 0;
}

static int download(Update *u, const char *commit)
{
    int done = 0;
    for (int i = 0; i < u->count; i++) {
        Profile *p = &u->items[i];
        if (!p->install)
            continue;
        report(u, "Downloading and verifying profiles", done, u->changes);
        Buffer b = { p->after, 0, BYTES };
        char url[196], id[41];
        snprintf(url, sizeof(url), RAW "%s/Configs/%s", commit, p->name);
        if (fetch(u, url, &b))
            return -1;
        if (b.length != BYTES || blob(p->after, id) || strcmp(id, p->next))
            return fail(u, "Git blob check failed. Nothing installed.");
        done++;
    }
    return 0;
}

static int matches(const char *path, const unsigned char *data, size_t length)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    while (length) {
        unsigned char buf[512];
        size_t want = length < sizeof(buf) ? length : sizeof(buf);
        if (fread(buf, 1, want, f) != want || memcmp(buf, data, want))
            break;
        data += want;
        length -= want;
    }
    int ok = !length && fgetc(f) == EOF && !ferror(f);
    return fclose(f) == 0 && ok;
}

static int absent(const char *path)
{
    struct stat st;
    return stat(path, &st) < 0 && errno == ENOENT;
}

/* Never truncate a destination or remove an unrelated temporary file. */
static int replace(const char *path, const unsigned char *data, size_t length,
                   int check_old, const unsigned char *old)
{
    char temp[PATH_LEN + 10];
    int fd = -1;
    for (int i = 0; i < 100; i++) {
        snprintf(temp, sizeof(temp), "%s.tmp%d", path, i);
        fd = open(temp, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd >= 0 || errno != EEXIST)
            break;
    }
    if (fd < 0)
        return -1;
    int ok = write(fd, data, length) == (ssize_t)length && fsync(fd) == 0;
    if (close(fd))
        ok = 0;
    ok = ok && matches(temp, data, length);
    if (ok && check_old)
        ok = old ? matches(path, old, BYTES) : absent(path);
    if (!ok || rename(temp, path)) {
        remove(temp);
        return -1;
    }
    return matches(path, data, length) ? 0 : -1;
}

static int backup(Profile *p)
{
    char dir[64], path[128];
    snprintf(dir, sizeof(dir), "Backups/%s", p->old);
    snprintf(path, sizeof(path), "%s/%s", dir, p->name);
    if ((mkdir("Backups", 0700) && errno != EEXIST) ||
        (mkdir(dir, 0700) && errno != EEXIST))
        return -1;
    if (matches(path, p->before, BYTES))
        return 0;
    return replace(path, p->before, BYTES, 1, NULL);
}

static int publish(Update *u, unsigned char *list)
{
    size_t used = 0;
    for (int i = 0; i < u->count; i++) {
        Profile *p = &u->items[i];
        const char *hash = p->install ? p->next : p->old;
        if (hash[0])
            used += (size_t)snprintf((char *)list + used, 80, "%s %s\n", hash, p->name);
        if (p->install && p->exists && backup(p))
            return fail(u, "Cannot save verified backup. Update stopped.");
    }
    /* A power cut can leave any prefix installed. On retry plan() verifies
     * each entry against both the last completed list and this intent list. */
    if (!used || replace(PENDING, list, used, 0, NULL))
        return fail(u, "Cannot save pending.txt. Check free space.");
    int done = 0;
    for (int i = 0; i < u->count; i++) {
        Profile *p = &u->items[i];
        if (!p->install)
            continue;
        report(u, "Installing verified profiles", done, u->changes);
        char path[PATH_LEN];
        profile_path(u, p, path);
        if (replace(path, p->after, BYTES, 1, p->exists ? p->before : NULL))
            return fail(u, "Write failed or file changed. Retry to resume.");
        done++;
    }
    if (rename(PENDING, MANAGED) || !matches(MANAGED, list, used))
        return fail(u, "Could not finalize managed.txt. Retry to resume.");
    return 0;
}

int update_profiles(const char *compat, void (*progress)(const char *, int, int),
                    char *status, size_t cap)
{
    Update u = { .compat = compat, .progress = progress, .status = status, .cap = cap };
    if (!status || !cap)
        return -1;
    if (!compat || compat[0] != '/' || strlen(compat) > PATH_LEN - 42)
        return fail(&u, "Invalid Compatibility path.");
    char path[PATH_LEN], commit[41];
    struct stat st;
    snprintf(path, sizeof(path), "%s/Configs", compat);
    if (stat(path, &st) || !S_ISDIR(st.st_mode))
        return fail(&u, "Compatibility/Configs is missing or inaccessible.");
    u.items = calloc(LIMIT, sizeof(Profile));
    if (!u.items)
        return fail(&u, "Not enough memory to check profiles.");
    int result = -1;
    if (read_list(&u, MANAGED, 0) || read_list(&u, PENDING, 1)) {
        fail(&u, "Check managed.txt and pending.txt in the app folder.");
        goto out;
    }
    report(&u, "Connecting to GitHub", 0, 1);
    if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
        fail(&u, "Could not initialize network library.");
        goto out;
    }
    int error = start_network(&u) || catalogue(&u, commit) || plan(&u) || download(&u, commit);
    if (u.curl)
        curl_easy_cleanup(u.curl);
    curl_global_cleanup();
    if (error)
        goto out;
    if (u.changes || u.recovery) {
        unsigned char *list = malloc((size_t)u.count * 80);
        report(&u, "Backing up original profiles", 0, 1);
        if (!list) {
            fail(&u, "Not enough memory to record profile changes.");
            goto out;
        }
        error = publish(&u, list);
        free(list);
        if (error)
            goto out;
    }
    snprintf(status, cap, "Updated %d. Custom kept %d. Git %.8s", u.changes, u.kept, commit);
    report(&u, "Profile check complete", 1, 1);
    result = 0;
out:
    free(u.items);
    return result;
}
