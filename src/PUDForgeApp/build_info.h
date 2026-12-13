#pragma once

// What this build is made from, for the title bar: the short commit ("" without git; "+" after it when the tree had
// changes not committed) and the build's date (UTC, YYYY-MM-DD).
const char* pfBuildCommit();
const char* pfBuildDate();
