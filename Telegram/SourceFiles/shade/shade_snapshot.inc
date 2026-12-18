/*
 * Compiled in the SQLite3MC translation unit. Like sqlite3_serialize,
 * read pages through the pager, so a single read transaction includes
 * committed WAL frames. Only used for a plaintext, read-only source.
 * Do not enable a writable sqlite_dbpage module on application databases.
 */
int shade_snapshot_chunk(
		sqlite3 *db,
		sqlite3_int64 offset,
		unsigned char *buffer,
		int capacity,
		int *written) {
	int rc = SQLITE_MISUSE;
	if (!db || offset < 0 || !buffer || capacity <= 0 || !written) {
		return rc;
	}
	*written = 0;
	sqlite3_mutex_enter(db->mutex);
	Btree *tree = db->aDb[0].pBt;
	if (tree && !db->autoCommit
			&& sqlite3BtreeTxnState(tree) == SQLITE_TXN_READ
			&& sqlite3_db_readonly(db, "main") == 1
			&& !sqlite3mcGetCodec(db, "main")) {
		sqlite3BtreeEnter(tree);
		const int size = sqlite3BtreeGetPageSize(tree);
		const sqlite3_int64 last = sqlite3BtreeLastPage(tree);
		if (size > 0 && capacity >= size && offset % size == 0
				&& offset / size < last) {
			Pager *pager = sqlite3BtreePager(tree);
			const sqlite3_int64 lockPage = PENDING_BYTE / size + 1;
			sqlite3_int64 page = offset / size + 1;
			rc = SQLITE_OK;
			while (page <= last && *written <= capacity - size) {
				if (page == lockPage) {
					/* SQLite reserves the entire locking page above 1 GiB. */
					memset(buffer + *written, 0, size);
				} else {
					DbPage *source = 0;
					rc = sqlite3PagerGet(pager, (Pgno)page, &source, 0);
					if (rc != SQLITE_OK) break;
					memcpy(buffer + *written, sqlite3PagerGetData(source), size);
					sqlite3PagerUnref(source);
				}
				*written += size;
				++page;
			}
			if (rc == SQLITE_OK && page > last) rc = SQLITE_DONE;
		}
		sqlite3BtreeLeave(tree);
	}
	sqlite3_mutex_leave(db->mutex);
	return rc;
}
