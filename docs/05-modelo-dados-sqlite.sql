-- =============================================================================
-- Estagigram (com.estagiarius.estagigram)
-- Fase 2 - Modelo de Dados SQLite Local (Compativel com SQLite 3.7+ / BB10 QSQLITE)
-- =============================================================================

PRAGMA journal_mode = WAL;
PRAGMA synchronous = NORMAL;
PRAGMA foreign_keys = ON;

-- 1. Controle de versao de esquema
CREATE TABLE IF NOT EXISTS schema_migrations (
    version INTEGER PRIMARY KEY,
    applied_at INTEGER NOT NULL,
    description TEXT NOT NULL
);

INSERT OR IGNORE INTO schema_migrations (version, applied_at, description)
VALUES (1, strftime('%s', 'now'), 'Initial Estagigram v1.0 schema with FTS4, outbox_queue, LRU cache, and Hub UDS state');

-- 2. Configuracoes locais da aplicacao (RF-14, RF-16, RNF-03, RNF-04)
CREATE TABLE IF NOT EXISTS app_settings (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL,
    updated_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now'))
);

INSERT OR IGNORE INTO app_settings (key, value) VALUES
    ('theme_mode', 'dark'),
    ('power_mode', 'realtime'),
    ('eco_interval_min', '5'),
    ('download_base_dir', '/accounts/1000/shared/downloads/Estagigram'),
    ('cache_limit_mb', '256'),
    ('auto_download_photos_wifi', '1'),
    ('auto_download_photos_cell', '0'),
    ('auto_download_videos', '0'),
    ('enter_sends', '1'),
    ('hub_open_in_card', '1');

-- 3. Proxies MTProto e SOCKS5 (RF-15)
CREATE TABLE IF NOT EXISTS proxies (
    proxy_id INTEGER PRIMARY KEY,
    server TEXT NOT NULL,
    port INTEGER NOT NULL CHECK (port BETWEEN 1 AND 65535),
    proxy_type TEXT NOT NULL CHECK (proxy_type IN ('socks5', 'mtproto')),
    username TEXT NOT NULL DEFAULT '',
    secret_or_password TEXT NOT NULL DEFAULT '',
    is_enabled INTEGER NOT NULL DEFAULT 0 CHECK (is_enabled IN (0, 1)),
    last_ping_ms INTEGER,
    updated_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now'))
);

-- 4. Pastas de chats (RF-16)
CREATE TABLE IF NOT EXISTS chat_folders (
    folder_id INTEGER PRIMARY KEY,
    title TEXT NOT NULL,
    icon_name TEXT NOT NULL DEFAULT '',
    sort_index INTEGER NOT NULL DEFAULT 0,
    include_contacts INTEGER NOT NULL DEFAULT 1,
    include_non_contacts INTEGER NOT NULL DEFAULT 1,
    include_groups INTEGER NOT NULL DEFAULT 1,
    include_channels INTEGER NOT NULL DEFAULT 1,
    include_bots INTEGER NOT NULL DEFAULT 1,
    exclude_muted INTEGER NOT NULL DEFAULT 0,
    exclude_read INTEGER NOT NULL DEFAULT 0,
    exclude_archived INTEGER NOT NULL DEFAULT 1
);

-- 5. Usuarios e contatos em cache (RF-03, RF-10)
CREATE TABLE IF NOT EXISTS users (
    user_id INTEGER PRIMARY KEY,
    first_name TEXT NOT NULL DEFAULT '',
    last_name TEXT NOT NULL DEFAULT '',
    username TEXT NOT NULL DEFAULT '',
    phone TEXT NOT NULL DEFAULT '',
    is_contact INTEGER NOT NULL DEFAULT 0 CHECK (is_contact IN (0, 1)),
    is_bot INTEGER NOT NULL DEFAULT 0 CHECK (is_bot IN (0, 1)),
    avatar_local_path TEXT NOT NULL DEFAULT '',
    status_text TEXT NOT NULL DEFAULT '',
    updated_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now'))
);

CREATE INDEX IF NOT EXISTS idx_users_username ON users(username);

-- 6. Lista de conversas (RF-03, RF-04, RNF-01)
CREATE TABLE IF NOT EXISTS chats (
    chat_id INTEGER PRIMARY KEY,
    chat_type TEXT NOT NULL CHECK (chat_type IN ('private', 'basic_group', 'supergroup', 'channel', 'secret')),
    title TEXT NOT NULL,
    username TEXT NOT NULL DEFAULT '',
    avatar_local_path TEXT NOT NULL DEFAULT '',
    is_pinned INTEGER NOT NULL DEFAULT 0 CHECK (is_pinned IN (0, 1)),
    is_archived INTEGER NOT NULL DEFAULT 0 CHECK (is_archived IN (0, 1)),
    is_muted INTEGER NOT NULL DEFAULT 0 CHECK (is_muted IN (0, 1)),
    unread_count INTEGER NOT NULL DEFAULT 0,
    last_msg_id INTEGER NOT NULL DEFAULT 0,
    last_msg_preview TEXT NOT NULL DEFAULT '',
    last_msg_sender TEXT NOT NULL DEFAULT '',
    last_msg_date INTEGER NOT NULL DEFAULT 0,
    last_msg_is_out INTEGER NOT NULL DEFAULT 0 CHECK (last_msg_is_out IN (0, 1)),
    last_msg_send_state TEXT NOT NULL DEFAULT 'none' CHECK (last_msg_send_state IN ('none', 'sending', 'sent', 'read', 'failed')),
    read_inbox_max_id INTEGER NOT NULL DEFAULT 0,
    read_outbox_max_id INTEGER NOT NULL DEFAULT 0,
    sort_order INTEGER NOT NULL DEFAULT 0,
    draft_text TEXT NOT NULL DEFAULT '',
    updated_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now'))
);

CREATE INDEX IF NOT EXISTS idx_chats_main_list
    ON chats(is_archived, is_pinned DESC, sort_order DESC, last_msg_date DESC);

CREATE TABLE IF NOT EXISTS chat_folder_items (
    folder_id INTEGER NOT NULL,
    chat_id INTEGER NOT NULL,
    PRIMARY KEY (folder_id, chat_id),
    FOREIGN KEY (folder_id) REFERENCES chat_folders(folder_id) ON DELETE CASCADE,
    FOREIGN KEY (chat_id) REFERENCES chats(chat_id) ON DELETE CASCADE
);

-- 7. Mensagens persistidas localmente (RF-05, RF-06, RF-07, RF-13, RNF-07)
CREATE TABLE IF NOT EXISTS messages (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    chat_id INTEGER NOT NULL,
    msg_id INTEGER NOT NULL,
    client_uuid TEXT NOT NULL DEFAULT '',
    sender_id INTEGER NOT NULL DEFAULT 0,
    sender_name TEXT NOT NULL DEFAULT '',
    is_outgoing INTEGER NOT NULL DEFAULT 0 CHECK (is_outgoing IN (0, 1)),
    content_type TEXT NOT NULL DEFAULT 'text' CHECK (
        content_type IN ('text', 'photo', 'document', 'voice', 'video', 'sticker', 'service', 'unsupported')
    ),
    text_plain TEXT NOT NULL DEFAULT '',
    entities_json TEXT NOT NULL DEFAULT '[]',
    reply_to_msg_id INTEGER NOT NULL DEFAULT 0,
    reply_preview_text TEXT NOT NULL DEFAULT '',
    forward_from_name TEXT NOT NULL DEFAULT '',
    is_edited INTEGER NOT NULL DEFAULT 0 CHECK (is_edited IN (0, 1)),
    send_state TEXT NOT NULL DEFAULT 'sent' CHECK (send_state IN ('sending', 'sent', 'read', 'failed')),
    media_file_id INTEGER NOT NULL DEFAULT 0,
    media_local_path TEXT NOT NULL DEFAULT '',
    media_thumb_path TEXT NOT NULL DEFAULT '',
    media_mime TEXT NOT NULL DEFAULT '',
    media_file_name TEXT NOT NULL DEFAULT '',
    media_size_bytes INTEGER NOT NULL DEFAULT 0,
    media_duration_sec INTEGER NOT NULL DEFAULT 0,
    media_width INTEGER NOT NULL DEFAULT 0,
    media_height INTEGER NOT NULL DEFAULT 0,
    voice_waveform_json TEXT NOT NULL DEFAULT '[]',
    web_preview_url TEXT NOT NULL DEFAULT '',
    web_preview_title TEXT NOT NULL DEFAULT '',
    web_preview_desc TEXT NOT NULL DEFAULT '',
    web_preview_thumb TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL,
    edited_at INTEGER NOT NULL DEFAULT 0,
    UNIQUE (chat_id, msg_id),
    FOREIGN KEY (chat_id) REFERENCES chats(chat_id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_messages_chat_history
    ON messages(chat_id, msg_id DESC);

CREATE INDEX IF NOT EXISTS idx_messages_client_uuid
    ON messages(client_uuid);

-- 8. Indice de busca textual offline (RF-10) usando FTS4 (compativel com BB10 QSQLITE)
CREATE VIRTUAL TABLE IF NOT EXISTS messages_fts USING fts4(
    chat_id,
    msg_id,
    text_plain
);

CREATE TRIGGER IF NOT EXISTS trg_messages_fts_insert
AFTER INSERT ON messages
BEGIN
    INSERT INTO messages_fts(docid, chat_id, msg_id, text_plain)
    VALUES (NEW.id, NEW.chat_id, NEW.msg_id, COALESCE(NEW.text_plain, ''));
END;

CREATE TRIGGER IF NOT EXISTS trg_messages_fts_update
AFTER UPDATE OF text_plain, msg_id ON messages
BEGIN
    DELETE FROM messages_fts WHERE docid = OLD.id;
    INSERT INTO messages_fts(docid, chat_id, msg_id, text_plain)
    VALUES (NEW.id, NEW.chat_id, NEW.msg_id, COALESCE(NEW.text_plain, ''));
END;

CREATE TRIGGER IF NOT EXISTS trg_messages_fts_delete
AFTER DELETE ON messages
BEGIN
    DELETE FROM messages_fts WHERE docid = OLD.id;
END;

-- 9. Fila de envio offline e controle de retry / FLOOD_WAIT (RNF-04, RNF-07)
CREATE TABLE IF NOT EXISTS outbox_queue (
    queue_id INTEGER PRIMARY KEY AUTOINCREMENT,
    client_uuid TEXT NOT NULL UNIQUE,
    chat_id INTEGER NOT NULL,
    action_type TEXT NOT NULL CHECK (action_type IN ('send_text', 'send_media', 'send_voice', 'edit_text', 'delete_msgs', 'forward_msgs', 'mark_read')),
    payload_json TEXT NOT NULL,
    status TEXT NOT NULL DEFAULT 'pending' CHECK (status IN ('pending', 'in_flight', 'waiting_flood', 'failed')),
    attempt_count INTEGER NOT NULL DEFAULT 0,
    next_retry_at INTEGER NOT NULL DEFAULT 0,
    last_error TEXT NOT NULL DEFAULT '',
    created_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now')),
    FOREIGN KEY (chat_id) REFERENCES chats(chat_id) ON DELETE CASCADE
);

CREATE INDEX IF NOT EXISTS idx_outbox_pending
    ON outbox_queue(status, next_retry_at ASC, queue_id ASC);

-- 10. Controle de cache de midia e politica LRU (RF-14, RNF-03)
CREATE TABLE IF NOT EXISTS media_cache (
    cache_key TEXT PRIMARY KEY,
    chat_id INTEGER NOT NULL DEFAULT 0,
    msg_id INTEGER NOT NULL DEFAULT 0,
    media_kind TEXT NOT NULL CHECK (media_kind IN ('avatar', 'thumb', 'photo', 'sticker', 'voice', 'video', 'document')),
    local_path TEXT NOT NULL UNIQUE,
    size_bytes INTEGER NOT NULL DEFAULT 0,
    is_pinned INTEGER NOT NULL DEFAULT 0 CHECK (is_pinned IN (0, 1)),
    last_accessed_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now')),
    created_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now'))
);

CREATE INDEX IF NOT EXISTS idx_media_cache_lru
    ON media_cache(is_pinned ASC, last_accessed_at ASC);

-- 11. Estado de sincronizacao com o BlackBerry Hub UDS (RF-11)
CREATE TABLE IF NOT EXISTS hub_sync_state (
    chat_id INTEGER PRIMARY KEY,
    hub_source_id TEXT NOT NULL UNIQUE,
    hub_sync_id TEXT NOT NULL,
    last_msg_id INTEGER NOT NULL DEFAULT 0,
    unread_count INTEGER NOT NULL DEFAULT 0,
    is_present_in_hub INTEGER NOT NULL DEFAULT 1 CHECK (is_present_in_hub IN (0, 1)),
    updated_at INTEGER NOT NULL DEFAULT (strftime('%s', 'now')),
    FOREIGN KEY (chat_id) REFERENCES chats(chat_id) ON DELETE CASCADE
);
