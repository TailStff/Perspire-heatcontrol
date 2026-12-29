#pragma once
#include "backup/backup_format.hpp"

namespace backup_detail {
// Validate application rules and references against the restoration transaction.
void validate_row(sqlite3* db,SectionId section,const json& row);
}
