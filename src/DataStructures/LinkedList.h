#pragma once
#include <stdint.h>
#include <stddef.h>

// Jednostruko povezana lista (za listu operatera na masteru).
// Nema svoj lokot, stiti je kriticna sekcija TK/TN.
template <typename T>
class LinkedList {
public:
    // funkcija koju ForEach poziva za svaki element
    typedef void (*VisitFn)(T value, void* ctx);

    LinkedList() {
        head = NULL;
        count = 0;
    }

    ~LinkedList() {
        while (head != NULL) {
            Node* next = head->next;
            delete head;
            head = next;
        }
    }

    // Dodaje na pocetak.
    void PushFront(T value) {
        Node* n = new Node;
        n->value = value;
        n->next = head;
        head = n;
        count++;
    }

    // Brise prvi element jednak value. Vraca false ako ga nema.
    bool Remove(T value) {
        Node* prev = NULL;
        Node* n = head;
        while (n != NULL) {
            if (n->value == value) {
                if (prev == NULL) head = n->next;
                else prev->next = n->next;
                delete n;
                count--;
                return true;
            }
            prev = n;
            n = n->next;
        }
        return false;
    }

    // Poziva fn za svaki element, od pocetka do kraja.
    void ForEach(VisitFn fn, void* ctx) {
        Node* n = head;
        while (n != NULL) {
            fn(n->value, ctx);
            n = n->next;
        }
    }

    uint32_t Count() { return count; }

private:
    struct Node {
        T value;
        Node* next;
    };

    Node* head;
    uint32_t count;
};