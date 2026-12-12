#include <stdio.h>
#include "TestFramework.h"
#include "Net/WsaInit.h"

// testovi su u posebnim fajlovima
void RunProtocolTests();
void RunNetTests();
void RunMsgIOTests();

int main() {
    WsaInit wsa;  // Winsock mora da se pokrene pre prvog soketa
    if (!wsa.Ok()) {
        printf("WSAStartup nije uspeo\n");
        return 1;
    }

    RunProtocolTests();
    RunNetTests();
    RunMsgIOTests();

    printf("Palih testova: %d\n", tf::FailedTests());
    return tf::FailedTests();
}