#include <iostream>
#include <fstream>
#include <vector>
#include <ctime>
#include <sstream>
using namespace std;

// ===== هيكل بيانات الملفات
struct FileEntry {
    string name;
    long long start;   
    long long size;
    bool deleted;
};

vector<FileEntry> table;

const string META = "meta.txt";
const string DATA = "data.bin";

// ===== دوال مساعدة =====
string nowTime() {
    time_t t = time(nullptr);
    char buf[40];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", localtime(&t));
    return string(buf);
}

// يقوم بتقسيم السطر على الفصل '|'
vector<string> splitPipe(const string &s) {
    vector<string> parts;
    string cur;
    for (char c : s) {
        if (c == '|') {
            parts.push_back(cur);
            cur.clear();
        } else cur.push_back(c);
    }
    parts.push_back(cur);
    return parts;
}

//  ميتاداتا 
// صيغة السطور في meta.txt:
// name|start|size|deleted
// name يمكن أن يحتوي مسافات لأننا نستخدم الفاصل '|'

void loadMeta() {
    table.clear();
    ifstream in(META);
    if (!in.is_open()) return;
    string line;
    while (getline(in, line)) {
        if (line.empty()) continue;
        auto parts = splitPipe(line);
        if (parts.size() != 4) continue; 
        FileEntry e;
        e.name = parts[0];
        try {
            e.start = stoll(parts[1]);
            e.size = stoll(parts[2]);
            e.deleted = (parts[3] == "1");
        } catch (...) {
            continue;
        }
        table.push_back(e);
    }
    in.close();
}

void saveMeta() {
    ofstream out(META, ios::trunc);
    for (auto &e : table) {
        out << e.name << "|" << e.start << "|" << e.size << "|" << (e.deleted ? "1" : "0") << "\n";
    }
    out.close();
}

//  أدوات إدارة المساحة=
// تبحث عن ملف موجود وغير محذوف
int findFile(const string &name) {
    for (int i = 0; i < (int)table.size(); ++i) {
        if (!table[i].deleted && table[i].name == name) return i;
    }
    return -1;
}

// تبحث أولاً عن بلوك محذوف كاف لإعادة الاستخدام (first-fit)
int findDeletedBlock(long long neededSize) {
    for (int i = 0; i < (int)table.size(); ++i) {
        if (table[i].deleted && table[i].size >= neededSize && table[i].start >= 0) return i;
    }
    return -1;
}

// ===== أوامر الملفات =====

void createFile(const string &name) {
    if (name.empty()) { cout << "Invalid name\n"; return; }
    if (findFile(name) != -1) { cout << "File exists!\n"; return; }

    // نجعل start = -1 للدلالة على أنه لا توجد بيانات بعد
    FileEntry e = {name, -1, 0, false};
    table.push_back(e);
    saveMeta();
    cout << "File created.\n";
}


void writeFile(const string &name, const string &text) {
    int idx = findFile(name);
    if (idx == -1) { cout << "File not found!\n"; return; }

    long long needed = (long long)text.size();

    // إذا للملف بيانات حالياً ونقدر نكتب مكانياً (new size <= old size)
    if (table[idx].start >= 0 && needed <= table[idx].size) {
        // Overwrite in-place
        fstream f(DATA, ios::in | ios::out | ios::binary);
        if (!f.is_open()) { cout << "Cannot open data file for writing.\n"; return; }
        f.seekp(table[idx].start);
        f.write(text.c_str(), text.size());
        // إذا قل الحجم، نترك الباقي كـ garbage أو يمكن تقليل size
        table[idx].size = needed;
        f.close();
        saveMeta();
        cout << "Written (in-place overwrite).\n";
        return;
    }

    // أما لو لا توجد بيانات أصلا (start == -1) أو الحجم الجديد أكبر
    // نجرب نلاقي بلوك محذوف كاف لإعادة الاستخدام
    int delIdx = findDeletedBlock(needed);
    if (delIdx != -1) {
        // إعادة استخدام البلوك المحذوف
        fstream f(DATA, ios::in | ios::out | ios::binary);
        if (!f.is_open()) { cout << "Cannot open data file for writing.\n"; return; }
        long long pos = table[delIdx].start;
        f.seekp(pos);
        f.write(text.c_str(), text.size());
        f.close();

        // نحدث مدخل الملف ليشير لهذا البلوك
        table[idx].start = pos;
        table[idx].size = needed;

        // نزيل البلوك المحذوف من قائمة (نجعل مدخله deleted=true للسلامة لكن الحجم قد يبقى)
        table[delIdx].deleted = true; // يبقى محجوز (أو يمكننا حذف المدخل)
        // ملاحظة: نُبقي سجل البلوك المحذوف كما هو إذا أردنا تتبع المساحات
        saveMeta();
        cout << "Written (reused deleted block).\n";
        return;
    }

    // وإلا: نكتب في نهاية data.bin (append)
    fstream f(DATA, ios::out | ios::binary | ios::app);
    if (!f.is_open()) { cout << "Cannot open data file for appending.\n"; return; }
    f.seekp(0, ios::end);
    long long pos = f.tellp();
    f.write(text.c_str(), text.size());
    f.close();

    table[idx].start = pos;
    table[idx].size = needed;
    saveMeta();
    cout << "Written (appended at end).\n";
}

void readFile(const string &name) {
    int idx = findFile(name);
    if (idx == -1) { cout << "File not found!\n"; return; }
    if (table[idx].start < 0 || table[idx].size == 0) {
        cout << "Content: (empty)\n";
        return;
    }

    ifstream in(DATA, ios::binary);
    if (!in.is_open()) { cout << "Cannot open data file for reading.\n"; return; }
    in.seekg(table[idx].start);
    vector<char> buf((size_t)table[idx].size);
    in.read(buf.data(), table[idx].size);
    in.close();

    cout << "Content: " << string(buf.begin(), buf.end()) << "\n";
}

void deleteFile(const string &name) {
    int idx = findFile(name);
    if (idx == -1) { cout << "File not found!\n"; return; }
    // نعلمه كمحذوف، لا نمسح البايتات فعليًا (لأننا ندير المساحة)
    table[idx].deleted = true;
    saveMeta();
    cout << "Deleted (marked).\n";
}

void listFiles() {
    for (auto &e : table) {
        if (!e.deleted) {
            cout << "- " << e.name << " (" << e.size << " bytes)";
            if (e.start >= 0) cout << " [start=" << e.start << "]";
            cout << "\n";
        }
    }
}

//  Main CLI
int main() {
    loadMeta();
    cout << "Mini File System (Fixed) — commands: create <name>, write <name> <text>, read <name>, delete <name>, ls, exit\n";

    string line;
    while (true) {
        cout << "> ";
        if (!getline(cin, line)) break;
        if (line.empty()) continue;

        // parse command
        string cmd;
        string rest;
        {
            stringstream ss(line);
            ss >> cmd;
            // rest of line (may contain spaces) :
            getline(ss, rest);
            if (!rest.empty() && rest[0] == ' ') rest.erase(0,1);
        }

        if (cmd == "create") createFile(rest);
        else if (cmd == "write") {
            
            
            string name;
            string text;
            stringstream ss(rest);
            ss >> name;
            if (name.empty()) { cout << "Usage: write <name> <text>\n"; continue; }
            getline(ss, text);
            if (!text.empty() && text[0] == ' ') text.erase(0,1);
            writeFile(name, text);
        }
        else if (cmd == "read") readFile(rest);
        else if (cmd == "delete") deleteFile(rest);
        else if (cmd == "ls") listFiles();
        else if (cmd == "exit") break;
        else cout << "Unknown command.\n";
    }

    return 0;
}
