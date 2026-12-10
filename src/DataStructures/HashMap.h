#pragma once
#include <stdint.h>
#include <stddef.h>

// Hes mapa: kljuc je ID RTU-a, vrednost je pokazivac na objekat.
// Mapa ne brise objekte, samo cuva pokazivace.
// Svaki bucket je lista (ulancavanje) za kljuceve sa istim hesom.
// Nema svoj lokot: na masteru se napuni na startu i posle se samo cita.
template <typename V>
class HashMap {
public:
    // funkcija koju ForEach poziva za svaki element
    typedef void (*VisitFn)(uint32_t key, V* value, void* ctx);

    HashMap(uint32_t buckets = 211) {
        if (buckets == 0) buckets = 1;
        bucketCount = buckets;
        table = new Node * [bucketCount];
        for (uint32_t i = 0; i < bucketCount; i++) table[i] = NULL;
        count = 0;
    }

    ~HashMap() {
        for (uint32_t i = 0; i < bucketCount; i++) {
            Node* n = table[i];
            while (n != NULL) {
                Node* next = n->next;
                delete n;
                n = next;
            }
        }
        delete[] table;
    }

    // Dodaje par. Vraca false ako kljuc vec postoji.
    bool Insert(uint32_t key, V* value) {
        if (Find(key) != NULL) return false;
        uint32_t b = key % bucketCount;
        Node* n = new Node;
        n->key = key;
        n->value = value;
        n->next = table[b];   // novi ide na pocetak liste
        table[b] = n;
        count++;
        return true;
    }

    // Vraca vrednost za kljuc, ili NULL ako ga nema.
    V* Find(uint32_t key) {
        Node* n = table[key % bucketCount];
        while (n != NULL) {
            if (n->key == key) return n->value;
            n = n->next;
        }
        return NULL;
    }

    // Brise kljuc i vraca njegovu vrednost, ili NULL ako ga nema.
    V* Remove(uint32_t key) {
        uint32_t b = key % bucketCount;
        Node* prev = NULL;
        Node* n = table[b];
        while (n != NULL) {
            if (n->key == key) {
                if (prev == NULL) table[b] = n->next;   // brisemo prvi u listi
                else prev->next = n->next;               // brisemo iz sredine ili sa kraja
                V* value = n->value;
                delete n;
                count--;
                return value;
            }
            prev = n;
            n = n->next;
        }
        return NULL;
    }

    uint32_t Count() { return count; }

    // Poziva fn za svaki element tacno jednom.
    void ForEach(VisitFn fn, void* ctx) {
        for (uint32_t i = 0; i < bucketCount; i++) {
            Node* n = table[i];
            while (n != NULL) {
                fn(n->key, n->value, ctx);
                n = n->next;
            }
        }
    }

    // Pravi novu tabelu sa newBuckets bucket-a i premesta sve cvorove u nju.
    // Koristi se samo na startu i u testovima.
    void Rehash(uint32_t newBuckets) {
        if (newBuckets == 0) newBuckets = 1;
        Node** newTable = new Node * [newBuckets];
        for (uint32_t i = 0; i < newBuckets; i++) newTable[i] = NULL;

        for (uint32_t i = 0; i < bucketCount; i++) {
            Node* n = table[i];
            while (n != NULL) {
                Node* next = n->next;
                uint32_t b = n->key % newBuckets;
                n->next = newTable[b];
                newTable[b] = n;
                n = next;
            }
        }
        delete[] table;
        table = newTable;
        bucketCount = newBuckets;
    }

private:
    struct Node {
        uint32_t key;
        V* value;
        Node* next;
    };

    Node** table;          // niz bucket-a, svaki je pocetak liste
    uint32_t bucketCount;
    uint32_t count;
};