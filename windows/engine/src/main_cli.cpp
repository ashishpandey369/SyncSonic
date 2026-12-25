#include "syncsonic_c_api.h"

#include <iostream>
#include <string>
#include <thread>
#include <vector>

int main(int argc, char** argv) {
    SyncSonicHandle h = ss_create();
    if (!h) {
        std::cerr << "Failed to create SyncSonic engine\n";
        return 1;
    }

    std::vector<SSDeviceInfo> outputs(32);
    int n_out = ss_list_devices(h, 0, outputs.data(), static_cast<int>(outputs.size()));
    std::cout << "=== SyncSonic Windows Audio Endpoints (" << n_out << ") ===\n";
    for (int i = 0; i < n_out; ++i) {
        std::cout << " [" << i << "] " << outputs[i].name
                  << (outputs[i].is_bluetooth ? " [Bluetooth]" : "")
                  << (outputs[i].is_default ? " [DEFAULT]" : "")
                  << " (" << outputs[i].sample_rate << " Hz, " << outputs[i].channels << " ch)\n";
    }

    if (argc > 1 && std::string(argv[1]) == "--list") {
        ss_destroy(h);
        return 0;
    }

    std::cout << "\nStarting SyncSonic TestTone + Network Room ('SyncSonic CLI')...\n";
    ss_set_source(h, 1, ""); // TestTone
    for (int i = 0; i < n_out; ++i) {
        if (outputs[i].is_bluetooth || outputs[i].is_default) {
            ss_set_output_enabled(h, outputs[i].id, 1);
            std::cout << " -> Enabled output: " << outputs[i].name << "\n";
        }
    }

    char ips[256]{};
    ss_get_local_ips(h, ips, sizeof(ips));
    ss_start_network_host(h, "SyncSonic PC", "", 1);
    ss_start_engine(h);
    std::cout << "Broadcasting on LAN IP(s): " << ips << " (UDP 47200/47201)\n";
    std::cout << "Press Enter to stop...\n";
    std::cin.get();

    ss_stop_engine(h);
    ss_stop_network_host(h);
    ss_destroy(h);
    return 0;
}
