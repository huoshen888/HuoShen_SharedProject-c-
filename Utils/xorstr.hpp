#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>

// 编译期字符串混淆（C++17 版本）
// 思路：字面量在编译期完成 Huffman 压缩 + CBC 异或，密文以常量形式落在二进制里，
//       运行期调用时才还原明文。对外入口为宏，支持 char / wchar_t。
namespace stdpp::xorstr {
    // 编译期 FNV-1a 32 位哈希
    [[nodiscard]] constexpr auto ct_hash(const char* data, const size_t size) noexcept -> uint32_t {
        uint32_t hash = 0x811C9DC5u;
        for (size_t i = 0; i < size; ++i) {
            hash = (hash ^ static_cast<unsigned char>(data[i])) * 0x01000193u;
        }
        return hash;
    }

    // 由种子推进一步（线性同余）
    [[nodiscard]] constexpr auto ct_rand(const uint32_t seed) noexcept -> uint32_t {
        return 1103515245u * seed + 12345u;
    }

    // 每加密一个字节推进一次的密钥序列
    [[nodiscard]] constexpr auto next_key(const uint32_t k) noexcept -> uint32_t {
        return k * 1664525u + 1013904223u;
    }

    namespace huff {
        constexpr size_t alphabet_size = 256;

        struct Node {
            uint32_t freq_{};
            int left_{-1};
            int right_{-1};
            int symbol_{-1};
            uint16_t min_symbol_{0xFFFF};
        };

        struct Code {
            uint64_t bits_{};
            uint8_t len_{};
        };

        struct CompressionMeta {
            size_t used_{};
            size_t original_bytes_{};
            size_t symbol_count_{};
            std::array<uint8_t, alphabet_size> symbols_{};
            std::array<uint32_t, alphabet_size> freqs_{};
            std::array<Code, alphabet_size> codes_{};
        };

        namespace detail {
            [[nodiscard]] constexpr auto node_less(const std::array<Node, alphabet_size * 2>& nodes, const int a, const int b) noexcept -> bool {
                if (nodes[a].freq_ != nodes[b].freq_) {
                    return nodes[a].freq_ < nodes[b].freq_;
                }
                return nodes[a].min_symbol_ < nodes[b].min_symbol_;
            }

            template<size_t N>
            constexpr auto write_bit(std::array<uint8_t, N>& out, size_t& bit_pos, const bool bit) noexcept -> void {
                const size_t byte_index = bit_pos / 8;
                const size_t bit_index = bit_pos % 8;
                if (bit) {
                    out[byte_index] = static_cast<uint8_t>(out[byte_index] | static_cast<uint8_t>(1u << bit_index));
                }
                ++bit_pos;
            }

            // 用频率表建 Huffman 树，返回根节点下标（-1 表示空输入）
            [[nodiscard]] constexpr auto build_tree(const std::array<uint32_t, alphabet_size>& freq, std::array<Node, alphabet_size * 2>& nodes, size_t& node_count) -> int {
                std::array<int, alphabet_size * 2> active{};
                size_t active_count = 0;

                for (size_t i = 0; i < alphabet_size; ++i) {
                    if (freq[i] != 0) {
                        Node n{};
                        n.freq_ = freq[i];
                        n.left_ = -1;
                        n.right_ = -1;
                        n.symbol_ = static_cast<int>(i);
                        n.min_symbol_ = static_cast<uint16_t>(i);
                        nodes[node_count] = n;
                        active[active_count++] = static_cast<int>(node_count++);
                    }
                }

                if (active_count == 0) {
                    return -1;
                }
                if (active_count == 1) {
                    return active[0];
                }

                while (active_count > 1) {
                    size_t min1 = 0;
                    size_t min2 = 1;

                    if (node_less(nodes, active[min2], active[min1])) {
                        const auto t = min1;
                        min1 = min2;
                        min2 = t;
                    }

                    for (size_t i = 2; i < active_count; ++i) {
                        if (node_less(nodes, active[i], active[min1])) {
                            min2 = min1;
                            min1 = i;
                        } else if (node_less(nodes, active[i], active[min2])) {
                            min2 = i;
                        }
                    }

                    const int a = active[min1];
                    const int b = active[min2];
                    int left = a;
                    int right = b;
                    if (node_less(nodes, b, a)) {
                        left = b;
                        right = a;
                    }

                    Node parent{};
                    parent.freq_ = nodes[left].freq_ + nodes[right].freq_;
                    parent.left_ = left;
                    parent.right_ = right;
                    parent.symbol_ = -1;
                    parent.min_symbol_ = nodes[left].min_symbol_ < nodes[right].min_symbol_ ? nodes[left].min_symbol_ : nodes[right].min_symbol_;
                    nodes[node_count] = parent;

                    const int parent_index = static_cast<int>(node_count++);
                    if (min1 > min2) {
                        const auto t = min1;
                        min1 = min2;
                        min2 = t;
                    }
                    active[min1] = parent_index;
                    active[min2] = active[active_count - 1];
                    --active_count;
                }

                return active[0];
            }

            // 递归生成每个字节的变长编码
            constexpr auto build_codes(const std::array<Node, alphabet_size * 2>& nodes, const int idx, std::array<Code, alphabet_size>& codes, const uint64_t bits = 0, const uint8_t len = 0) noexcept -> void {
                if (idx < 0) {
                    return;
                }
                const auto& n = nodes[idx];
                if (n.symbol_ >= 0) {
                    Code c{};
                    c.bits_ = bits;
                    c.len_ = static_cast<uint8_t>(len == 0 ? 1 : len);
                    codes[static_cast<size_t>(n.symbol_)] = c;
                    return;
                }
                build_codes(nodes, n.left_, codes, bits, static_cast<uint8_t>(len + 1));
                build_codes(nodes, n.right_, codes, bits | uint64_t{1} << len, static_cast<uint8_t>(len + 1));
            }

            // 把字符数组按字节展开（避免 reinterpret_cast，常量表达式里不允许）
            template<typename CharT, size_t N>
            [[nodiscard]] constexpr auto to_bytes(const std::array<CharT, N>& input) {
                std::array<uint8_t, N * sizeof(CharT)> bytes{};
                for (size_t i = 0; i < N; ++i) {
                    using U = std::make_unsigned_t<CharT>;
                    const U v = static_cast<U>(input[i]);
                    for (size_t b = 0; b < sizeof(CharT); ++b) {
                        bytes[i * sizeof(CharT) + b] = static_cast<uint8_t>(v >> (b * 8) & 0xFFu);
                    }
                }
                return bytes;
            }
        }

        // 统计频率、建树、算出压缩后占用字节数
        template<typename CharT, size_t N>
        [[nodiscard]] constexpr auto analyze_bytes(const std::array<CharT, N>& input) -> CompressionMeta {
            CompressionMeta meta{};
            meta.original_bytes_ = N * sizeof(CharT);

            auto bytes = detail::to_bytes(input);

            std::array<uint32_t, alphabet_size> full_freq{};
            for (auto c : bytes) {
                ++full_freq[c];
            }

            std::array<Node, alphabet_size * 2> nodes{};
            size_t node_count = 0;
            const int root = detail::build_tree(full_freq, nodes, node_count);
            if (root < 0) {
                return meta;
            }

            detail::build_codes(nodes, root, meta.codes_);

            size_t bit_pos = 0;
            for (auto c : bytes) {
                bit_pos += meta.codes_[c].len_;
            }
            meta.used_ = (bit_pos + 7) / 8;

            for (size_t i = 0; i < alphabet_size; ++i) {
                if (full_freq[i] != 0) {
                    meta.symbols_[meta.symbol_count_] = static_cast<uint8_t>(i);
                    meta.freqs_[meta.symbol_count_] = full_freq[i];
                    ++meta.symbol_count_;
                }
            }

            return meta;
        }

        template<size_t UsedBytes, size_t SymbolCount>
        struct CompressedExact {
            std::array<uint8_t, UsedBytes> data_{};
            std::array<uint8_t, SymbolCount> symbols_{};
            std::array<uint32_t, SymbolCount> freqs_{};
            size_t original_bytes_{};
            size_t used_{};
        };

        // 按分析结果把字节流压成变长位流
        template<size_t Used, size_t SymbolCount, typename CharT, size_t N>
        [[nodiscard]] constexpr auto compress_bytes_exact(const std::array<CharT, N>& input, const CompressionMeta& meta) {
            CompressedExact<Used, SymbolCount> result{};
            result.original_bytes_ = N * sizeof(CharT);
            result.used_ = Used;

            for (size_t i = 0; i < SymbolCount; ++i) {
                result.symbols_[i] = meta.symbols_[i];
                result.freqs_[i] = meta.freqs_[i];
            }

            auto bytes = detail::to_bytes(input);
            size_t bit_pos = 0;
            for (auto c : bytes) {
                const auto& code = meta.codes_[c];
                for (uint8_t i = 0; i < code.len_; ++i) {
                    detail::write_bit(result.data_, bit_pos, (code.bits_ >> i & 1ull) != 0);
                }
            }

            return result;
        }

        // 运行期解压：用随密文保存的频率表重建树，再逐位还原
        template<typename CharT, size_t N, size_t MaxCompressed, size_t SymbolCount>
        [[nodiscard]] auto decompress_bytes(const std::array<uint8_t, MaxCompressed>& input,
                                            const size_t used,
                                            const std::array<uint8_t, SymbolCount>& symbols,
                                            const std::array<uint32_t, SymbolCount>& freqs,
                                            const size_t original_bytes) {
            std::array<CharT, N> out{};
            std::array<uint8_t, N * sizeof(CharT)> bytes{};

            std::array<uint32_t, alphabet_size> full_freq{};
            for (size_t i = 0; i < SymbolCount; ++i) {
                full_freq[symbols[i]] = freqs[i];
            }

            std::array<Node, alphabet_size * 2> nodes{};
            size_t node_count = 0;
            const int root = detail::build_tree(full_freq, nodes, node_count);
            if (root < 0 || original_bytes == 0) {
                return std::pair<std::array<CharT, N>, size_t>{out, size_t{0}};
            }

            if (nodes[root].symbol_ >= 0) {
                const auto value = static_cast<uint8_t>(nodes[root].symbol_);
                for (size_t i = 0; i < original_bytes && i < bytes.size(); ++i) {
                    bytes[i] = value;
                }
            } else {
                volatile size_t out_i = 0;
                volatile size_t bit_pos = 0;
                const size_t total_bits = used * 8;
                int cur = root;

                while (bit_pos < total_bits && out_i < original_bytes) {
                    const bool bit = (static_cast<uint8_t>(input[bit_pos / 8] >> (bit_pos % 8) & 1u)) != 0;
                    ++bit_pos;
                    cur = bit ? nodes[cur].right_ : nodes[cur].left_;
                    if (cur >= 0 && nodes[cur].symbol_ >= 0) {
                        bytes[out_i++] = static_cast<uint8_t>(nodes[cur].symbol_);
                        cur = root;
                    }
                }
            }

            for (volatile size_t i = 0; i < N; ++i) {
                using U = std::make_unsigned_t<CharT>;
                U value{};
                for (size_t b = 0; b < sizeof(CharT); ++b) {
                    const size_t idx = i * sizeof(CharT) + b;
                    if (idx < bytes.size()) {
                        value = static_cast<U>(value | static_cast<U>(static_cast<U>(bytes[idx]) << (b * 8)));
                    }
                }
                out[i] = static_cast<CharT>(value);
            }

            return std::pair<std::array<CharT, N>, size_t>{out, N};
        }
    }

    // CBC 方式加密一个字节（prev_cipher 参与链式异或）
    template<typename CharT>
    [[nodiscard]] constexpr auto cbc_encrypt_byte(CharT plain, CharT& prev_cipher, uint32_t& key) noexcept -> CharT {
        key = next_key(key);
        const auto k = static_cast<CharT>(static_cast<uint8_t>(key & 0xFFu));
        const CharT cipher = static_cast<CharT>(plain ^ k ^ prev_cipher);
        prev_cipher = cipher;
        return cipher;
    }

    // 对应的解密
    template<typename CharT>
    [[nodiscard]] auto cbc_decrypt_byte(CharT cipher, volatile CharT& prev_cipher, uint32_t& key) noexcept -> CharT {
        key = next_key(key);
        const auto k = static_cast<CharT>(static_cast<uint8_t>(key & 0xFFu));
        const CharT plain = static_cast<CharT>(cipher ^ k ^ prev_cipher);
        prev_cipher = cipher;
        return plain;
    }

    namespace detail {
        // 编译期常量形式的密文存储（种子、密钥、IV、频率表 + 奇偶拆分的密文）
        template<size_t UsedBytes, size_t SymbolCount>
        struct StorageT {
            std::array<uint8_t, (UsedBytes + 1) / 2> even_{};
            std::array<uint8_t, UsedBytes / 2> odd_{};
            uint32_t seed_{};
            uint32_t key_{};
            uint8_t iv_{};
            uint32_t original_bytes_{};
            std::array<uint8_t, SymbolCount> symbols_{};
            std::array<uint32_t, SymbolCount> freqs_{};
        };

        template<size_t Used, size_t SymbolCount>
        [[nodiscard]] constexpr auto build_payload(uint32_t seed, const huff::CompressedExact<Used, SymbolCount>& compressed) -> StorageT<Used, SymbolCount> {
            StorageT<Used, SymbolCount> storage{};
            storage.seed_ = seed;
            storage.key_ = seed ^ 0xA5A5A5A5u;
            storage.iv_ = static_cast<uint8_t>((seed >> 8) % 0xFFu + 1u);
            storage.original_bytes_ = static_cast<uint32_t>(compressed.original_bytes_);

            for (size_t i = 0; i < SymbolCount; ++i) {
                storage.symbols_[i] = compressed.symbols_[i];
                storage.freqs_[i] = compressed.freqs_[i];
            }

            uint8_t prev = storage.iv_;
            uint32_t key = storage.key_;
            size_t even_idx = 0;
            size_t odd_idx = 0;

            // 密文按下标奇偶拆到两个数组，进一步打散可读性
            for (size_t i = 0; i < Used; ++i) {
                const uint8_t cipher = cbc_encrypt_byte(static_cast<uint8_t>(compressed.data_[i]), prev, key);
                if (i & 1u) {
                    storage.odd_[odd_idx++] = cipher;
                } else {
                    storage.even_[even_idx++] = cipher;
                }
            }

            return storage;
        }

        // 字面量长度（末位是 0 时不计入）
        template<typename CharT, size_t N>
        [[nodiscard]] constexpr auto array_length(const CharT (&s)[N]) noexcept -> size_t {
            (void)s;
            return (N > 0 && s[N - 1] == CharT(0)) ? N - 1 : N;
        }

        // 把 char/wchar_t 数组拷成编译期 std::array
        template<size_t M, typename CharT, size_t N>
        [[nodiscard]] constexpr auto trim(const CharT (&s)[N]) noexcept -> std::array<CharT, M> {
            std::array<CharT, M> out{};
            for (size_t i = 0; i < M && i < N; ++i) {
                out[i] = s[i];
            }
            return out;
        }

        // 取数组中第 b 个字节（按小端展开），避免 reinterpret_cast
        template<typename CharT, size_t N>
        [[nodiscard]] constexpr auto byte_at(const std::array<CharT, N>& a, size_t b) noexcept -> uint8_t {
            using U = std::make_unsigned_t<CharT>;
            const U v = static_cast<U>(a[b / sizeof(CharT)]);
            return static_cast<uint8_t>(v >> ((b % sizeof(CharT)) * 8) & 0xFFu);
        }

        // 由内容派生种子：同一段文本得到的密文恒定，不同文本互不相同
        template<typename CharT, size_t N>
        [[nodiscard]] constexpr auto content_seed(const std::array<CharT, N>& a) noexcept -> uint32_t {
            uint32_t h = 0x811C9DC5u;
            for (size_t i = 0; i < N * sizeof(CharT); ++i) {
                h = (h ^ byte_at(a, i)) * 0x01000193u;
            }
            return ct_rand(h);
        }

        // 把一组整数打包成字节数组（ARRAY_XOR 用）
        template<typename... V>
        [[nodiscard]] constexpr auto byte_array(V... v) noexcept -> std::array<uint8_t, sizeof...(V)> {
            return std::array<uint8_t, sizeof...(V)>{ static_cast<uint8_t>(v)... };
        }

        // 运行期解密：先 CBC 还原、再 Huffman 解压，明文只落在栈上临时数组
        template<typename CharT, size_t N, size_t Used, size_t SymbolCount>
        [[nodiscard]] auto decrypt_to_string(const StorageT<Used, SymbolCount>& storage) -> std::basic_string<CharT> {
            std::array<uint8_t, Used> tmp{};
            volatile uint8_t prev = storage.iv_;
            uint32_t key = storage.key_;
            volatile size_t even_idx = 0;
            volatile size_t odd_idx = 0;

            for (size_t i = 0; i < Used; ++i) {
                const uint8_t cipher = (i & 1u) ? storage.odd_[odd_idx++] : storage.even_[even_idx++];
                tmp[i] = cbc_decrypt_byte(cipher, prev, key);
            }

            const auto [decompressed, out_size] = huff::decompress_bytes<CharT, N>(tmp, Used, storage.symbols_, storage.freqs_, storage.original_bytes_);
            return std::basic_string<CharT>(decompressed.begin(), decompressed.begin() + static_cast<std::ptrdiff_t>(out_size));
        }

        // 字节数组版解密
        template<size_t N, size_t Used, size_t SymbolCount>
        [[nodiscard]] auto decrypt_to_bytes(const StorageT<Used, SymbolCount>& storage) -> std::array<uint8_t, N> {
            std::array<uint8_t, Used> tmp{};
            volatile uint8_t prev = storage.iv_;
            uint32_t key = storage.key_;
            volatile size_t even_idx = 0;
            volatile size_t odd_idx = 0;

            for (size_t i = 0; i < Used; ++i) {
                const uint8_t cipher = (i & 1u) ? storage.odd_[odd_idx++] : storage.even_[even_idx++];
                tmp[i] = cbc_decrypt_byte(cipher, prev, key);
            }

            const auto [decompressed, out_size] = huff::decompress_bytes<uint8_t, N>(tmp, Used, storage.symbols_, storage.freqs_, storage.original_bytes_);

            std::array<uint8_t, N> out{};
            for (size_t i = 0; i < out_size && i < N; ++i) {
                out[i] = decompressed[i];
            }
            return out;
        }

        // 延迟解密句柄：只保存指向编译期密文的引用
        template<size_t Used, size_t SymbolCount, typename CharT, size_t N>
        class ObfRef {
        public:
            constexpr explicit ObfRef(const StorageT<Used, SymbolCount>& storage) noexcept : ref_(storage) {}

            [[nodiscard]] auto decrypt() const -> std::basic_string<CharT> {
                return decrypt_to_string<CharT, N>(ref_);
            }

            [[nodiscard]] static constexpr auto original_size() noexcept -> size_t {
                return N;
            }

            [[nodiscard]] static constexpr auto encrypted_payload_size() noexcept -> size_t {
                return Used;
            }

            [[nodiscard]] static constexpr auto static_storage_size() noexcept -> size_t {
                return sizeof(StorageT<Used, SymbolCount>);
            }

        private:
            const StorageT<Used, SymbolCount>& ref_;
        };

        template<typename CharT, size_t N, size_t Used, size_t SymbolCount>
        [[nodiscard]] constexpr auto make_ref(const StorageT<Used, SymbolCount>& storage) noexcept -> ObfRef<Used, SymbolCount, CharT, N> {
            return ObfRef<Used, SymbolCount, CharT, N>(storage);
        }
    }
}

// 公共宏：编译期生成三个局部常量，运行期才解密
// xorstr_len_ 长度；xorstr_in_ 字符数组；xorstr_meta_ 频率/编码分析；xorstr_st_ 密文存储
#define XORSTR_DETAIL_BUILD(lit)                                                                      \
    constexpr size_t xorstr_len_ = ::stdpp::xorstr::detail::array_length(lit);                        \
    constexpr auto xorstr_in_ = ::stdpp::xorstr::detail::trim<xorstr_len_>(lit);                      \
    constexpr auto xorstr_meta_ = ::stdpp::xorstr::huff::analyze_bytes(xorstr_in_);                   \
    constexpr auto xorstr_pack_ = ::stdpp::xorstr::huff::compress_bytes_exact<                        \
        xorstr_meta_.used_, xorstr_meta_.symbol_count_>(xorstr_in_, xorstr_meta_);                    \
    constexpr auto xorstr_st_ = ::stdpp::xorstr::detail::build_payload<                               \
        xorstr_meta_.used_, xorstr_meta_.symbol_count_>(                                              \
        ::stdpp::xorstr::detail::content_seed(xorstr_in_), xorstr_pack_)

// 与上面相同，但密文声明为 static，便于取地址交给延迟解密句柄
#define XORSTR_DETAIL_BUILD_STATIC(lit)                                                               \
    constexpr size_t xorstr_len_ = ::stdpp::xorstr::detail::array_length(lit);                        \
    constexpr auto xorstr_in_ = ::stdpp::xorstr::detail::trim<xorstr_len_>(lit);                      \
    constexpr auto xorstr_meta_ = ::stdpp::xorstr::huff::analyze_bytes(xorstr_in_);                   \
    constexpr auto xorstr_pack_ = ::stdpp::xorstr::huff::compress_bytes_exact<                        \
        xorstr_meta_.used_, xorstr_meta_.symbol_count_>(xorstr_in_, xorstr_meta_);                    \
    static constexpr auto xorstr_st_ = ::stdpp::xorstr::detail::build_payload<                        \
        xorstr_meta_.used_, xorstr_meta_.symbol_count_>(                                              \
        ::stdpp::xorstr::detail::content_seed(xorstr_in_), xorstr_pack_)

// 一次性取解密后的 std::basic_string
#define XORSTR(lit)                                                                                   \
    ([] {                                                                                             \
        XORSTR_DETAIL_BUILD(lit);                                                                     \
        return ::stdpp::xorstr::detail::decrypt_to_string<                                            \
            decltype(xorstr_in_)::value_type, xorstr_len_>(xorstr_st_);                               \
    }())

// 取延迟解密句柄，obj.decrypt() 时才还原
#define XORSTR_OBJ(lit)                                                                               \
    ([] {                                                                                             \
        XORSTR_DETAIL_BUILD_STATIC(lit);                                                              \
        return ::stdpp::xorstr::detail::make_ref<                                                     \
            decltype(xorstr_in_)::value_type, xorstr_len_>(xorstr_st_);                               \
    }())

#define XORSTR_S(str) XORSTR(str)
#define XORSTR_SO(str) XORSTR_OBJ(str)

// 字节数组版：ARRAY_XOR(1, 2, 3, 0xFF) 得到解密后的 std::array<uint8_t, N>
#define ARRAY_XOR(...)                                                                                \
    ([] {                                                                                             \
        constexpr auto xorstr_in_ = ::stdpp::xorstr::detail::byte_array(__VA_ARGS__);                 \
        constexpr auto xorstr_meta_ = ::stdpp::xorstr::huff::analyze_bytes(xorstr_in_);               \
        constexpr auto xorstr_pack_ = ::stdpp::xorstr::huff::compress_bytes_exact<                    \
            xorstr_meta_.used_, xorstr_meta_.symbol_count_>(xorstr_in_, xorstr_meta_);                \
        constexpr auto xorstr_st_ = ::stdpp::xorstr::detail::build_payload<                           \
            xorstr_meta_.used_, xorstr_meta_.symbol_count_>(                                          \
            ::stdpp::xorstr::detail::content_seed(xorstr_in_), xorstr_pack_);                         \
        return ::stdpp::xorstr::detail::decrypt_to_bytes<xorstr_in_.size()>(xorstr_st_);              \
    }())

#define CT_SEED (stdpp::xorstr::ct_hash(__TIME__, sizeof(__TIME__)))
