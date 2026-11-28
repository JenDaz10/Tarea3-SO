#include <iostream>
#include <vector>
#include <string>
#include <random>
#include <thread>
#include <mutex>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <algorithm>
#include <cstdint>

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
    std::vector<FileInfo> files;

    int next_file_id = 1;
    int files_created = 0;
    int files_deleted = 0;
    long long total_accesses = 0;
    long long access_operations = 0;
    std::string stop_reason = "Simulacion finalizada.";

    std::mutex mtx;
    std::atomic<bool> running{true};
    std::mt19937 rng;

    static constexpr int POINTER_SIZE_BYTES = 4;

    int calculate_external_fragmentation_blocks() const {
        if (mechanism != Mechanism::CONTIGUOUS || free_blocks == 0) {
            return 0;
        }
        int max_hole = 0;
        int current_hole = 0;
        for (int i = 0; i < total_blocks; ++i) {
            if (disk[i].file_id == -1) {
                current_hole++;
                if (current_hole > max_hole) max_hole = current_hole;
            } else {
                current_hole = 0;
            }
        }
        return free_blocks - max_hole;
    }

    int find_contiguous_space(int needed) const {
        int current_hole = 0;
        int start = -1;
        for (int i = 0; i < total_blocks; ++i) {
            if (disk[i].file_id == -1) {
                if (current_hole == 0) start = i;
                current_hole++;
                if (current_hole == needed) return start;
            } else {
                current_hole = 0;
                start = -1;
            }
        }
        return -1;
    }

    std::vector<int> find_any_free_blocks(int needed) const {
        std::vector<int> found;
        found.reserve(static_cast<size_t>(needed));
        for (int i = 0; i < total_blocks && static_cast<int>(found.size()) < needed; ++i) {
            if (disk[i].file_id == -1) {
                found.push_back(i);
            }
        }
        return found;
    }

    void interruptible_sleep_ms(int total_ms) {
        int elapsed = 0;
        while (running.load() && elapsed < total_ms) {
            int step = std::min(100, total_ms - elapsed);
            std::this_thread::sleep_for(std::chrono::milliseconds(step));
            elapsed += step;
        }
    }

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
          disk(static_cast<size_t>(total_blocks)),
          rng(std::random_device{}()) {}

    void create_file_event() {
        std::lock_guard<std::mutex> lock(mtx);
        if (!running.load()) return;

        std::uniform_int_distribution<int> dist(min_file_kb, max_file_kb);
        int file_size_kb = dist(rng);
        long long file_size_bytes = static_cast<long long>(file_size_kb) * 1024LL;

        FileInfo f;
        f.id = next_file_id;
        f.size_kb = file_size_kb;

        if (mechanism == Mechanism::CONTIGUOUS) {
            int blocks_needed = static_cast<int>((file_size_bytes + block_size_bytes - 1) / block_size_bytes);
            if (blocks_needed == 0) blocks_needed = 1;

            if (free_blocks < blocks_needed) {
                stop_reason = "Espacio insuficiente en disco (requeridos: " + std::to_string(blocks_needed) +
                              " bloques, libres: " + std::to_string(free_blocks) + ").";
                running.store(false);
                return;
            }

            int start = find_contiguous_space(blocks_needed);
            if (start == -1) {
                stop_reason = "Fragmentacion externa impide asignacion contigua (requeridos: " +
                              std::to_string(blocks_needed) + " bloques contiguos, libres totales: " +
                              std::to_string(free_blocks) + ").";
                running.store(false);
                return;
            }

            f.start_block = start;
            f.data_blocks_count = blocks_needed;
            f.total_blocks_used = blocks_needed;
            for (int i = 0; i < blocks_needed; ++i) {
                disk[start + i].file_id = f.id;
                disk[start + i].next_block = -1;
                disk[start + i].is_index = false;
                f.data_blocks.push_back(start + i);
            }
            free_blocks -= blocks_needed;

        } else if (mechanism == Mechanism::LINKED) {
            int usable_bytes = block_size_bytes - POINTER_SIZE_BYTES;
            int blocks_needed = static_cast<int>((file_size_bytes + usable_bytes - 1) / usable_bytes);
            if (blocks_needed == 0) blocks_needed = 1;

            if (free_blocks < blocks_needed) {
                stop_reason = "Espacio insuficiente en disco para asignacion enlazada (requeridos: " +
                              std::to_string(blocks_needed) + " bloques, libres: " + std::to_string(free_blocks) + ").";
                running.store(false);
                return;
            }

            std::vector<int> allocated = find_any_free_blocks(blocks_needed);
            f.start_block = allocated[0];
            f.data_blocks_count = blocks_needed;
            f.total_blocks_used = blocks_needed;
            f.data_blocks = allocated;

            for (int i = 0; i < blocks_needed; ++i) {
                int curr = allocated[static_cast<size_t>(i)];
                disk[curr].file_id = f.id;
                disk[curr].is_index = false;
                disk[curr].next_block = (i + 1 < blocks_needed) ? allocated[static_cast<size_t>(i + 1)] : -1;
            }
            free_blocks -= blocks_needed;

        } else if (mechanism == Mechanism::INDEXED) {
            int data_blocks_needed = static_cast<int>((file_size_bytes + block_size_bytes - 1) / block_size_bytes);
            if (data_blocks_needed == 0) data_blocks_needed = 1;

            int ptrs_per_block = block_size_bytes / POINTER_SIZE_BYTES;
            int index_blocks_needed = 1;
            if (data_blocks_needed > ptrs_per_block) {
                int usable_ptrs = ptrs_per_block - 1;
                index_blocks_needed = (data_blocks_needed + usable_ptrs - 1) / usable_ptrs;
            }

            int total_needed = data_blocks_needed + index_blocks_needed;
            if (free_blocks < total_needed) {
                stop_reason = "Espacio insuficiente en disco para asignacion indexada (requeridos: " +
                              std::to_string(total_needed) + " bloques [" + std::to_string(data_blocks_needed) +
                              " datos + " + std::to_string(index_blocks_needed) + " indice], libres: " +
                              std::to_string(free_blocks) + ").";
                running.store(false);
                return;
            }

            std::vector<int> allocated = find_any_free_blocks(total_needed);
            f.data_blocks_count = data_blocks_needed;
            f.total_blocks_used = total_needed;
            f.start_block = allocated[0];

            for (int i = 0; i < index_blocks_needed; ++i) {
                int idx_blk = allocated[static_cast<size_t>(i)];
                disk[idx_blk].file_id = f.id;
                disk[idx_blk].is_index = true;
                disk[idx_blk].index_entries.clear();
                disk[idx_blk].next_block = (i + 1 < index_blocks_needed) ? allocated[static_cast<size_t>(i + 1)] : -1;
                f.index_blocks.push_back(idx_blk);
            }

            int data_offset = index_blocks_needed;
            int cap_per_idx = (index_blocks_needed == 1) ? ptrs_per_block : (ptrs_per_block - 1);

            for (int i = 0; i < data_blocks_needed; ++i) {
                int data_blk = allocated[static_cast<size_t>(data_offset + i)];
                disk[data_blk].file_id = f.id;
                disk[data_blk].is_index = false;
                disk[data_blk].next_block = -1;
                f.data_blocks.push_back(data_blk);

                int idx_block_pos = i / cap_per_idx;
                int idx_blk = f.index_blocks[static_cast<size_t>(idx_block_pos)];
                disk[idx_blk].index_entries.push_back(data_blk);
            }
            free_blocks -= total_needed;
        }

        files.push_back(f);
        next_file_id++;
        files_created++;

        int ext_frag = calculate_external_fragmentation_blocks();
        std::cout << "[CREAR] Archivo #" << f.id << " (" << f.size_kb << " KB) -> "
                  << f.total_blocks_used << " bloques asignados (Inicio: #" << f.start_block << "). "
                  << "Libres: " << free_blocks << "/" << total_blocks
                  << " | Frag. externa: " << ext_frag << " bloques.\n";
    }

    void delete_file_event() {
        std::lock_guard<std::mutex> lock(mtx);
        if (!running.load() || files.empty()) return;

        std::uniform_int_distribution<size_t> dist(0, files.size() - 1);
        size_t idx = dist(rng);
        FileInfo f = files[idx];

        for (int b : f.data_blocks) {
            disk[b].file_id = -1;
            disk[b].next_block = -1;
            disk[b].is_index = false;
        }
        for (int b : f.index_blocks) {
            disk[b].file_id = -1;
            disk[b].next_block = -1;
            disk[b].is_index = false;
            disk[b].index_entries.clear();
        }

        free_blocks += f.total_blocks_used;
        files.erase(files.begin() + static_cast<std::ptrdiff_t>(idx));
        files_deleted++;

        int ext_frag = calculate_external_fragmentation_blocks();
        std::cout << "[ELIMINAR] Archivo #" << f.id << " eliminado (" << f.total_blocks_used
                  << " bloques liberados). Libres: " << free_blocks << "/" << total_blocks
                  << " | Frag. externa: " << ext_frag << " bloques.\n";
    }

    void access_file_event() {
        std::lock_guard<std::mutex> lock(mtx);
        if (!running.load() || files.empty()) return;

        std::uniform_int_distribution<size_t> file_dist(0, files.size() - 1);
        const FileInfo& f = files[file_dist(rng)];

        long long file_bytes = static_cast<long long>(f.size_kb) * 1024LL;
        std::uniform_int_distribution<long long> byte_dist(0, file_bytes - 1);
        long long logical_byte = byte_dist(rng);

        int usable_bytes = (mechanism == Mechanism::LINKED)
                               ? (block_size_bytes - POINTER_SIZE_BYTES)
                               : block_size_bytes;
        int logical_block = static_cast<int>(logical_byte / usable_bytes);
        if (logical_block >= f.data_blocks_count) {
            logical_block = f.data_blocks_count - 1;
        }

        int physical_block = -1;
        int accesses = 0;

        if (mechanism == Mechanism::CONTIGUOUS) {
            physical_block = f.start_block + logical_block;
            accesses = 1;
        } else if (mechanism == Mechanism::LINKED) {
            int curr = f.start_block;
            accesses = 1;
            for (int step = 0; step < logical_block; ++step) {
                curr = disk[curr].next_block;
                accesses++;
            }
            physical_block = curr;
        } else if (mechanism == Mechanism::INDEXED) {
            int ptrs_per_block = block_size_bytes / POINTER_SIZE_BYTES;
            int cap_per_idx = (f.index_blocks.size() == 1) ? ptrs_per_block : (ptrs_per_block - 1);

            int curr_idx_blk = f.start_block;
            int remaining = logical_block;
            accesses = 1;

            while (remaining >= cap_per_idx && disk[curr_idx_blk].next_block != -1) {
                curr_idx_blk = disk[curr_idx_blk].next_block;
                remaining -= cap_per_idx;
                accesses++;
            }

            physical_block = disk[curr_idx_blk].index_entries[static_cast<size_t>(remaining)];
            accesses++;
        }

        total_accesses += accesses;
        access_operations++;

        std::cout << "[ACCESO] Archivo #" << f.id << " | Posicion logica: byte " << logical_byte
                  << " (bloque logico " << logical_block << ") -> Bloque fisico: #" << physical_block
                  << " | Accesos requeridos: " << accesses << "\n";
    }

    void run() {
        std::cout << "\n=== INICIANDO SIMULACION ===\n";
        std::cout << "Disco: " << disk_size_mb << " MB | Bloque: " << block_size_kb
                  << " KB | Total bloques: " << total_blocks << "\n";
        std::cout << "Rango archivos: [" << min_file_kb << " KB, " << max_file_kb << " KB]\n";
        std::cout << "Los eventos de eliminacion y acceso comenzaran a los 30 segundos...\n\n";

        std::thread creator_thread([this]() {
            while (running.load()) {
                create_file_event();
                interruptible_sleep_ms(2000);
            }
        });

        std::thread deleter_thread([this]() {
            interruptible_sleep_ms(30000);
            while (running.load()) {
                delete_file_event();
                interruptible_sleep_ms(5000);
            }
        });

        std::thread accessor_thread([this]() {
            interruptible_sleep_ms(30000);
            while (running.load()) {
                access_file_event();
                interruptible_sleep_ms(5000);
            }
        });

        creator_thread.join();
        deleter_thread.join();
        accessor_thread.join();

        print_statistics();
    }

    void print_statistics() {
        int used_blocks = total_blocks - free_blocks;
        double usage_pct = (static_cast<double>(used_blocks) / total_blocks) * 100.0;
        int ext_frag_blocks = calculate_external_fragmentation_blocks();
        double ext_frag_pct = (static_cast<double>(ext_frag_blocks) / total_blocks) * 100.0;
        double avg_accesses = (access_operations > 0)
                                  ? (static_cast<double>(total_accesses) / static_cast<double>(access_operations))
                                  : 0.0;

        std::cout << "\n=============================================\n";
        std::cout << "          SIMULACION FINALIZADA              \n";
        std::cout << "=============================================\n";
        std::cout << "Motivo de termino: " << stop_reason << "\n\n";
        std::cout << std::fixed << std::setprecision(2);
        std::cout << "Utilizacion del disco: " << used_blocks << " / " << total_blocks
                  << " bloques (" << usage_pct << "%)\n";
        std::cout << "Archivos creados:      " << files_created << "\n";
        std::cout << "Archivos eliminados:   " << files_deleted << "\n";
        std::cout << "Archivos activos:      " << files.size() << "\n";
        std::cout << "Fragmentacion externa: " << ext_frag_blocks << " bloques ("
                  << (ext_frag_blocks * block_size_kb) << " KB | " << ext_frag_pct << "% del disco)\n";
        std::cout << "Accesos realizados:    " << access_operations << "\n";
        std::cout << "Promedio de accesos:   " << avg_accesses << " accesos/operacion\n";
        std::cout << "=============================================\n";
    }
};

int read_positive_int(const std::string& prompt) {
    int val;
    while (true) {
        std::cout << prompt;
        if (std::cin >> val && val > 0) {
            return val;
        }
        std::cout << "Error: ingrese un numero entero positivo valido.\n";
        std::cin.clear();
        std::cin.ignore(10000, '\n');
    }
}

int main() {
    std::cout << "=== Simulador de Asignacion de Archivos (SO) ===\n";

    int disk_mb = read_positive_int("Tamano del disco (MB): ");
    int block_kb = 0;
    while (true) {
        block_kb = read_positive_int("Tamano de cada bloque (KB): ");
        if (block_kb <= disk_mb * 1024 && (block_kb * 1024) > 8) {
            break;
        }
        std::cout << "Error: el tamano del bloque debe ser menor o igual al disco ("
                  << (disk_mb * 1024) << " KB).\n";
    }

    int mech_input = 0;
    while (true) {
        std::cout << "Mecanismo de asignacion:\n"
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

    int min_kb = read_positive_int("Tamano minimo de archivo (KB): ");
    int max_kb = 0;
    while (true) {
        max_kb = read_positive_int("Tamano maximo de archivo (KB): ");
        if (max_kb >= min_kb && max_kb <= disk_mb * 1024) {
            break;
        }
        std::cout << "Error: el maximo debe ser >= al minimo y <= al tamano del disco.\n";
    }

    DiskSimulator sim(disk_mb, block_kb, static_cast<Mechanism>(mech_input), min_kb, max_kb);
    sim.run();

    return 0;
}