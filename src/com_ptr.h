// Copyright (c) 2026 Greg
#pragma once

#include <windows.h>

// Минимальная замена ATL/WRL: хранит одну COM-ссылку и освобождает её при замене или выходе из области видимости.
template <class T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { Reset(); }

    ComPtr(const ComPtr& other) : ptr_(other.ptr_)
    {
        if (ptr_)
            ptr_->AddRef();
    }

    ComPtr(ComPtr&& other) noexcept : ptr_(other.ptr_) { other.ptr_ = nullptr; }

    ComPtr& operator=(const ComPtr& other)
    {
        // Без проверки на себя Reset() мог бы освободить единственную ссылку до того, как её скопируют.
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            if (ptr_)
                ptr_->AddRef();
        }
        return *this;
    }

    ComPtr& operator=(ComPtr&& other) noexcept
    {
        if (this != &other) {
            Reset();
            ptr_ = other.ptr_;
            other.ptr_ = nullptr;
        }
        return *this;
    }

    // Сырой указатель забираем с AddRef: вызывающий код может сразу сделать Release, не заботясь о нашем владении.
    ComPtr& operator=(T* raw)
    {
        Reset();
        ptr_ = raw;
        if (ptr_)
            ptr_->AddRef();
        return *this;
    }

    T* Get() const { return ptr_; }
    // Адрес для out-параметров COM (QueryInterface, Create...): старую ссылку освобождаем, иначе вызов перезапишет указатель с утечкой.
    T** Put()
    {
        Reset();
        return &ptr_;
    }
    T* operator->() const { return ptr_; }
    explicit operator bool() const { return ptr_ != nullptr; }

    void Reset()
    {
        if (ptr_) {
            ptr_->Release();
            ptr_ = nullptr;
        }
    }

private:
    T* ptr_ = nullptr;
};
