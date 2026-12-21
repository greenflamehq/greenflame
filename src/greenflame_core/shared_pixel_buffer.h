#pragma once

namespace greenflame::core {

[[nodiscard]] uint64_t Next_shared_pixel_buffer_id() noexcept;

// Immutable copy-on-assign pixel buffer shared across Annotation copies,
// undo snapshots, and edit previews in O(1) time.
class SharedPixelBuffer final {
  public:
    SharedPixelBuffer() = default;

    SharedPixelBuffer(std::vector<uint8_t> bytes) { Assign(std::move(bytes)); }

    SharedPixelBuffer(size_t count, uint8_t value) { Assign(count, value); }

    SharedPixelBuffer &operator=(std::vector<uint8_t> bytes) {
        Assign(std::move(bytes));
        return *this;
    }

    [[nodiscard]] bool Empty() const noexcept {
        return !storage_ || storage_->bytes.empty();
    }

    [[nodiscard]] size_t Size() const noexcept {
        return storage_ ? storage_->bytes.size() : 0u;
    }

    [[nodiscard]] uint8_t const *Data() const noexcept {
        return storage_ ? storage_->bytes.data() : nullptr;
    }

    [[nodiscard]] uint8_t Front() const noexcept {
        return (storage_ && !storage_->bytes.empty()) ? storage_->bytes.front()
                                                      : uint8_t{0};
    }

    [[nodiscard]] uint8_t operator[](size_t index) const noexcept {
        return storage_->bytes[index];
    }

    [[nodiscard]] std::span<const uint8_t> Span() const noexcept {
        return storage_ ? std::span<const uint8_t>(storage_->bytes)
                        : std::span<const uint8_t>{};
    }

    [[nodiscard]] operator std::span<const uint8_t>() const noexcept { return Span(); }

    [[nodiscard]] uint64_t Id() const noexcept { return storage_ ? storage_->id : 0u; }

    void Clear() noexcept { storage_.reset(); }

    void Assign(std::vector<uint8_t> bytes) {
        if (bytes.empty()) {
            storage_.reset();
            return;
        }
        storage_ = std::make_shared<Storage const>(
            Storage{Next_shared_pixel_buffer_id(), std::move(bytes)});
    }

    void Assign(size_t count, uint8_t value) {
        if (count == 0) {
            storage_.reset();
            return;
        }
        Assign(std::vector<uint8_t>(count, value));
    }

    void Assign(std::span<const uint8_t> bytes) {
        if (bytes.empty()) {
            storage_.reset();
            return;
        }
        Assign(std::vector<uint8_t>(bytes.begin(), bytes.end()));
    }

    [[nodiscard]] bool operator==(SharedPixelBuffer const &other) const noexcept {
        if (storage_ == other.storage_) {
            return true;
        }
        if (Empty() && other.Empty()) {
            return true;
        }
        if (!storage_ || !other.storage_) {
            return false;
        }
        return storage_->bytes == other.storage_->bytes;
    }

    [[nodiscard]] bool operator==(std::vector<uint8_t> const &other) const noexcept {
        if (!storage_) {
            return other.empty();
        }
        return storage_->bytes == other;
    }

  private:
    struct Storage final {
        uint64_t id = 0;
        std::vector<uint8_t> bytes = {};
    };

    std::shared_ptr<Storage const> storage_ = {};
};

} // namespace greenflame::core
