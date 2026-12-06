/* Included after gdrive_http_json_req. The caller holds the cross-process
   directory lock and has already checked all pages of the parent's listing. */
static bool gdrive_id_error(char *err, size_t cap, const char *message) {
    if (err && cap) sv_strlcpy(err, message, cap);
    return false;
}

static bool gdrive_valid_reserved_id(const char *id) {
    return id && *id && strlen(id) < 128 &&
           strspn(id, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") == strlen(id);
}

static bool gdrive_reserved_id_path(const char *parent, const char *name, bool recovery, char path[SV_MAX_PATH]) {
    // Drive's real parent ID (including the account-specific My Drive root ID)
    // scopes the reservation even before the account email has been fetched.
    char key[1024], appdata[SV_MAX_PATH], hash_hex[65];
    int len = snprintf(key, sizeof(key), "%c:%s:%s", recovery ? 'R' : 'F', parent, name);
    uint8_t digest[32];
    if (len < 0 || (size_t)len >= sizeof(key) || !sv_sha256_bytes(key, (size_t)len, digest)) return false;
    for (size_t i = 0; i < sizeof(digest); ++i)
        snprintf(hash_hex + i * 2, 3, "%02x", (unsigned)digest[i]);
    sv_get_appdata_dir(appdata, sizeof(appdata));
    len = snprintf(path, SV_MAX_PATH, "%s\\DriveFolderIds\\%s", appdata, hash_hex);
    return len > 0 && (size_t)len + 4 < SV_MAX_PATH; // atomic writer appends ".tmp"
}

static bool gdrive_store_reserved_id(const char *path, const char *id, bool confirmed,
                                     char *err, size_t cap) {
    char record[130];
    int n = snprintf(record, sizeof(record), "%c%s", confirmed ? '+' : '?', id);
    return (n > 1 && (size_t)n < sizeof(record) && sv_write_entire_file(path, record, (size_t)n)) ||
           gdrive_id_error(err, cap, "无法保存 Google Drive 目录 ID，已暂停创建。");
}

// Search-discovered folders must use the same reservation key as new folders.
// For a default backup root the caller passes "game_saver" for every legacy alias.
static bool gdrive_remember_folder(const char *parent, const char *key, bool recovery, const char *id,
                                   char *err, size_t cap) {
    char path[SV_MAX_PATH], *record = nullptr;
    if (!gdrive_valid_reserved_id(id) || !gdrive_reserved_id_path(parent, key, recovery, path))
        return gdrive_id_error(err, cap, "无法保存已有的 Google Drive 目录 ID。");
    size_t size = 0;
    if (sv_read_entire_file(path, &record, &size)) {
        bool same = size == strlen(id) + 1 && record[0] == '+' && !memcmp(record + 1, id, size - 1);
        free(record);
        if (same) return true;
    }
    return gdrive_store_reserved_id(path, id, true, err, cap);
}

typedef enum GDriveReservedState {
    GD_RESERVED_ERROR,
    GD_RESERVED_MATCH,
    GD_RESERVED_MISSING,
    GD_RESERVED_CHANGED
} GDriveReservedState;

static GDriveReservedState gdrive_check_reserved_id(SvOAuthCloudConfig *gd, const char *id,
                                                    const char *parent, const char *name, bool recovery, bool aliases,
                                                    char *err, size_t cap) {
    char url[384];
    snprintf(url, sizeof(url), "https://www.googleapis.com/drive/v3/files/%s?fields=id,name,mimeType,parents,trashed,appProperties&supportsAllDrives=true", id);
    cJSON *item = nullptr;
    int status = 0;
    if (!gdrive_http_json_req(gd, "GET", url, nullptr, &item, &status, err, cap)) {
        cJSON_Delete(item);
        return status == 404 ? GD_RESERVED_MISSING : GD_RESERVED_ERROR;
    }
    GDriveReservedState state = GD_RESERVED_ERROR;
    const char *got_id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, "id"));
    const char *got_name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, "name"));
    const char *mime = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(item, "mimeType"));
    const cJSON *trashed = cJSON_GetObjectItemCaseSensitive(item, "trashed");
    const cJSON *parents = cJSON_GetObjectItemCaseSensitive(item, "parents");
    if (got_id && strcmp(got_id, id) == 0 && got_name && mime && cJSON_IsBool(trashed) &&
        (cJSON_IsTrue(trashed) || cJSON_IsArray(parents))) {
        const cJSON *properties = cJSON_GetObjectItemCaseSensitive(item, "appProperties");
        const char *role = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(properties, "gameSaverRole"));
        bool marked = role && strcmp(role, "recovery") == 0;
        bool right_parent = false;
        const cJSON *entry;
        cJSON_ArrayForEach(entry, parents) {
            if (cJSON_IsString(entry) && strcmp(entry->valuestring, parent) == 0) right_parent = true;
        }
        bool valid_name = strcmp(got_name, name) == 0;
        if (aliases && strcmp(name, "game_saver") == 0) {
            valid_name = sv_strcasecmp(got_name, "game_saver") == 0 ||
                         sv_strcasecmp(got_name, "GameSaver") == 0 || sv_strcasecmp(got_name, "SaveVault") == 0;
        }
        bool match = !cJSON_IsTrue(trashed) && right_parent && valid_name &&
                     strcmp(mime, "application/vnd.google-apps.folder") == 0 && marked == recovery;
        state = match ? GD_RESERVED_MATCH : GD_RESERVED_CHANGED;
    } else {
        gdrive_id_error(err, cap, "Google Drive 返回了不完整的目录信息。");
    }
    cJSON_Delete(item);
    return state;
}

static bool gdrive_reserved_folder(SvOAuthCloudConfig *gd, const char *parent, const char *name,
                                   bool recovery, bool aliases, bool allow_create,
                                   char *out, size_t cap, char *err, size_t errcap) {
    char path[SV_MAX_PATH], id[128] = "";
    if (!out || !cap || !gdrive_valid_reserved_id(parent) || !name || !*name ||
        !gdrive_reserved_id_path(parent, name, recovery, path))
        return gdrive_id_error(err, errcap, "无法确定 Google Drive 目录 ID 的本机记录位置。");
    out[0] = '\0';
    if (err && errcap) err[0] = '\0';
    char *record = nullptr;
    size_t size = 0;
    if (sv_read_entire_file(path, &record, &size)) {
        bool valid = size >= 2 && size <= sizeof(id) && (record[0] == '+' || record[0] == '?') &&
                     strlen(record) == size && gdrive_valid_reserved_id(record + 1);
        bool confirmed = valid && record[0] == '+';
        if (valid) sv_strlcpy(id, record + 1, sizeof(id));
        free(record);
        if (!valid) return gdrive_id_error(err, errcap, "本机 Google Drive 目录 ID 记录无效。");
        GDriveReservedState state = gdrive_check_reserved_id(gd, id, parent, name, recovery, aliases, err, errcap);
        if (state == GD_RESERVED_ERROR) return false;
        if (state == GD_RESERVED_MATCH) {
            if (!confirmed && !gdrive_store_reserved_id(path, id, true, err, errcap)) return false;
            if (strlen(id) >= cap) return gdrive_id_error(err, errcap, "Google Drive 目录 ID 过长。");
            sv_strlcpy(out, id, cap);
            return true;
        }
        if (state == GD_RESERVED_CHANGED || confirmed) id[0] = '\0';
    } else {
        wchar_t *wpath = sv_utf8_to_wide(path);
        if (!wpath) return gdrive_id_error(err, errcap, "Google Drive 目录 ID 路径无效。");
        DWORD attr = GetFileAttributesW(wpath);
        DWORD cause = GetLastError();
        free(wpath);
        if (attr != INVALID_FILE_ATTRIBUTES || (cause != ERROR_FILE_NOT_FOUND && cause != ERROR_PATH_NOT_FOUND))
            return gdrive_id_error(err, errcap, "无法读取本机 Google Drive 目录 ID 记录。");
    }

    if (!allow_create) {
        if (err && errcap) err[0] = '\0';
        return false;
    }
    if (!*id) {
        cJSON *result = nullptr;
        if (!gdrive_http_json_req(gd, "GET", "https://www.googleapis.com/drive/v3/files/generateIds?count=1&space=drive",
                                  nullptr, &result, nullptr, err, errcap)) return false;
        const cJSON *ids = cJSON_GetObjectItemCaseSensitive(result, "ids");
        const char *next = cJSON_GetStringValue(cJSON_GetArrayItem(ids, 0));
        if (gdrive_valid_reserved_id(next)) sv_strlcpy(id, next, sizeof(id));
        cJSON_Delete(result);
        if (!*id) return gdrive_id_error(err, errcap, "Google Drive 未返回有效的预分配目录 ID。");
        // Commit the intent before POST. An indeterminate response must retry this same ID.
        if (!gdrive_store_reserved_id(path, id, false, err, errcap)) return false;
    }
    if (strlen(id) >= cap) return gdrive_id_error(err, errcap, "Google Drive 目录 ID 过长。");
    cJSON *meta = cJSON_CreateObject();
    cJSON *parents = cJSON_AddArrayToObject(meta, "parents");
    bool valid = cJSON_AddStringToObject(meta, "id", id) && cJSON_AddStringToObject(meta, "name", name) &&
                 cJSON_AddStringToObject(meta, "mimeType", "application/vnd.google-apps.folder") &&
                 parents && cJSON_AddItemToArray(parents, cJSON_CreateString(parent));
    if (valid && recovery) valid = cJSON_AddStringToObject(cJSON_AddObjectToObject(meta, "appProperties"),
                                                            "gameSaverRole", "recovery") != nullptr;
    char *body = valid ? cJSON_PrintUnformatted(meta) : nullptr;
    cJSON_Delete(meta);
    if (!body) return gdrive_id_error(err, errcap, "无法准备 Google Drive 目录元数据。");
    cJSON *created = nullptr;
    int status = 0;
    bool sent = gdrive_http_json_req(gd, "POST", "https://www.googleapis.com/drive/v3/files?fields=id",
                                     body, &created, &status, err, errcap);
    cJSON_free(body);
    const char *got = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(created, "id"));
    bool ok = sent && got && strcmp(got, id) == 0;
    cJSON_Delete(created);
    if (!ok && (sent || status == 0 || status == 409 || status >= 500))
        ok = gdrive_check_reserved_id(gd, id, parent, name, recovery, aliases, nullptr, 0) == GD_RESERVED_MATCH;
    if (!ok) {
        if (sent) gdrive_id_error(err, errcap, "Google Drive 未确认预分配的目录 ID。");
        return false;
    }
    if (!gdrive_store_reserved_id(path, id, true, err, errcap)) return false;
    sv_strlcpy(out, id, cap);
    if (err && errcap) err[0] = '\0';
    return true;
}

static bool gdrive_create_reserved_folder(SvOAuthCloudConfig *gd, const char *parent, const char *name,
                                          bool recovery, char *out, size_t cap, char *err, size_t errcap) {
    return gdrive_reserved_folder(gd, parent, name, recovery, false, true, out, cap, err, errcap);
}
