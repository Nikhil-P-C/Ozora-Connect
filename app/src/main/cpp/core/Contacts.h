// core/Contacts.h - saved phones and the names you gave them.
// A phone is recognised by the id its app sends once linked, by its Wi-Fi Direct address, or (because some phones
// change that address) by its Wi-Fi Direct name when only one nearby phone has it.
#pragma once
#include <mutex>
#include <string>
#include <vector>
#include "core/Util.h"

namespace om {

struct Contact { std::string id, address, radio, name; };

inline std::string cleanField(std::string s) { for (char& c : s) if (static_cast<unsigned char>(c) < 32) c = ' '; return trim(s); }

class Contacts {
public:
    void load(const std::string& path) {
        std::lock_guard<std::mutex> l(m_mutex);
        m_path = path; m_list.clear();
        size_t n = 0;
        if (char* d = static_cast<char*>(SDL_LoadFile(path.c_str(), &n))) {
            for (const std::string& line : split(std::string(d, n), '\n')) {
                const auto f = split(line, '\t');
                if (f.size() == 4 && !f[3].empty()) m_list.push_back({f[0], f[1], f[2], f[3]});
            }
            SDL_free(d);
        }
    }
    std::vector<Contact> all() const { std::lock_guard<std::mutex> l(m_mutex); return m_list; }

    // index of the contact this is, or -1
    int find(const std::string& id, const std::string& address, const std::string& radio, bool radioUnique = true) const {
        std::lock_guard<std::mutex> l(m_mutex);
        return findLocked(id, address, radio, radioUnique);
    }
    std::string nameFor(const std::string& id, const std::string& radio) const {
        std::lock_guard<std::mutex> l(m_mutex);
        const int i = findLocked(id, "", radio, true);
        return i < 0 ? radio : m_list[size_t(i)].name;
    }
    // index < 0 adds. Empty fields in `c` keep what was saved before.
    void put(int index, Contact c) {
        std::lock_guard<std::mutex> l(m_mutex);
        c.name = cleanField(c.name); c.radio = cleanField(c.radio);
        if (index >= 0 && index < int(m_list.size())) {
            Contact& o = m_list[size_t(index)];
            if (!c.id.empty()) o.id = c.id;
            if (!c.address.empty()) o.address = c.address;
            if (!c.radio.empty()) o.radio = c.radio;
            if (!c.name.empty()) o.name = c.name;
        } else if (!c.name.empty()) m_list.push_back(c);
        saveLocked();
    }
    void erase(int index) {
        std::lock_guard<std::mutex> l(m_mutex);
        if (index >= 0 && index < int(m_list.size())) { m_list.erase(m_list.begin() + index); saveLocked(); }
    }

private:
    int findLocked(const std::string& id, const std::string& address, const std::string& radio, bool radioUnique) const {
        for (size_t i = 0; i < m_list.size(); ++i) if (!id.empty() && m_list[i].id == id) return int(i);
        for (size_t i = 0; i < m_list.size(); ++i) if (!address.empty() && m_list[i].address == address) return int(i);
        if (radioUnique && !radio.empty())
            for (size_t i = 0; i < m_list.size(); ++i)          // a different known id means a different phone
                if (m_list[i].radio == radio && (id.empty() || m_list[i].id.empty())) return int(i);
        return -1;
    }
    void saveLocked() {
        std::string s;
        for (const Contact& c : m_list) s += c.id + "\t" + c.address + "\t" + c.radio + "\t" + c.name + "\n";
        SDL_SaveFile(m_path.c_str(), s.data(), s.size());
    }
    mutable std::mutex m_mutex;
    std::vector<Contact> m_list;
    std::string m_path;
};

} // namespace om
