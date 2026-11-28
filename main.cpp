#include <iostream>
#include <vector>
#include <string>

enum class Mechanism {
    CONTIGUOUS = 1,
    LINKED = 2,
    INDEXED = 3
};

struct Block {
    int file_id = -1;
    int next_block = -1;
    bool is_index = false;
    std::vector<int> index_entries;
};

struct FileInfo {
    int id;
    int size_kb;
    int data_blocks_count;
    int total_blocks_used;
    int start_block;
    std::vector<int> data_blocks;
    std::vector<int> index_blocks;
};

class DiskSimulator {
private:
    int disk_size_mb;
    int block_size_kb;
    int block_size_bytes;
    int total_blocks;
    int free_blocks;
    Mechanism mechanism;
    int min_file_kb;
    int max_file_kb;
    std::vector<Block> disk;

public:
    DiskSimulator(int disk_mb, int block_kb, Mechanism mech, int min_kb, int max_kb)
        : disk_size_mb(disk_mb),
          block_size_kb(block_kb),
          block_size_bytes(block_kb * 1024),
          total_blocks((disk_mb * 1024) / block_kb),
          free_blocks(total_blocks),
          mechanism(mech),
          min_file_kb(min_kb),
          max_file_kb(max_kb),
          disk(static_cast<size_t>(total_blocks)) {}

    void print_config() const {
        std::cout << "\n=== CONFIGURACIÓN INICIAL ===\n";
        std::cout << "Disco: " << disk_size_mb << " MB (" << (disk_size_mb * 1024) << " KB)\n";
        std::cout << "Bloque: " << block_size_kb << " KB (" << block_size_bytes << " bytes)\n";
        std::cout << "Total bloques: " << total_blocks << " (Libres: " << free_blocks << ")\n";
        std::cout << "Mecanismo: " << static_cast<int>(mechanism) << "\n";
        std::cout << "Rango archivos: [" << min_file_kb << " KB, " << max_file_kb << " KB]\n";
    }
};

int read_positive_int(const std::string& prompt) {
    int val;
    while (true) {
        std::cout << prompt;
        if (std::cin >> val && val > 0) {
            return val;
        }
        std::cout << "Error: ingrese un número entero positivo válido.\n";
        std::cin.clear();
        std::cin.ignore(10000, '\n');
    }
}

int main() {
    std::cout << "=== Simulador de Asignación de Archivos (SO) ===\n";

    int disk_mb = read_positive_int("Tamaño del disco (MB): ");
    int block_kb = 0;
    while (true) {
        block_kb = read_positive_int("Tamaño de cada bloque (KB): ");
        if (block_kb <= disk_mb * 1024 && (block_kb * 1024) > 8) {
            break;
        }
        std::cout << "Error: el tamaño del bloque debe ser menor o igual al disco ("
                  << (disk_mb * 1024) << " KB).\n";
    }

    int mech_input = 0;
    while (true) {
        std::cout << "Mecanismo de asignación:\n"
                  << "  1. Contigua\n"
                  << "  2. Enlazada\n"
                  << "  3. Indexada\n"
                  << "Seleccione (1-3): ";
        if (std::cin >> mech_input && mech_input >= 1 && mech_input <= 3) {
            break;
        }
        std::cout << "Error: seleccione 1, 2 o 3.\n";
        std::cin.clear();
        std::cin.ignore(10000, '\n');
    }

    int min_kb = read_positive_int("Tamaño mínimo de archivo (KB): ");
    int max_kb = 0;
    while (true) {
        max_kb = read_positive_int("Tamaño máximo de archivo (KB): ");
        if (max_kb >= min_kb && max_kb <= disk_mb * 1024) {
            break;
        }
        std::cout << "Error: el máximo debe ser >= al mínimo y <= al tamaño del disco.\n";
    }

    DiskSimulator sim(disk_mb, block_kb, static_cast<Mechanism>(mech_input), min_kb, max_kb);
    sim.print_config();

    return 0;
}