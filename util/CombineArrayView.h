#pragma once

/// stl
#include <span>
#include <vector>
#include <cstdint>
#include <algorithm> 
#include <iterator>  

/// <summary>
/// メモリ上で分散している複数の配列を管理する
/// 要素に対しての編集は認めるが、要素の追加や削除は認めない(メモリの操作はしない)
/// </summary>
template<typename T>
class CombinedArrayView{
public:

    CombinedArrayView() = default;

    // 任意の配列・コンテナをまとめて受け取る
    template <typename... Arrays>
    CombinedArrayView(Arrays&... arrays){
        (add(std::span<T>(arrays)),...);
    }

private:

    struct Slice{
        std::span<T> span; // T* data と size_t size の代わり
        size_t offset;     // 全体の中での開始インデックス
    };

    std::vector<Slice> slices_;
    size_t totalSize_ = 0;

public:
    class Iterator{
        const std::vector<Slice>* slices_;
        size_t sliceIdx_;
        size_t elem_idx_;

    public:
        using iterator_category = std::forward_iterator_tag;
        using value_type        = T;
        using difference_type   = std::ptrdiff_t;
        using pointer           = T*;
        using reference         = T&;

        Iterator(const std::vector<Slice>* slices,size_t slice_idx,size_t elem_idx)
            : slices_(slices),sliceIdx_(slice_idx),elem_idx_(elem_idx){}

        reference operator*() const{
            return (*slices_)[sliceIdx_].span[elem_idx_];
        }

        pointer operator->() const{
            return &(*slices_)[sliceIdx_].span[elem_idx_];
        }

        Iterator& operator++(){
            ++elem_idx_;
            // span.size() で終端判定
            if(elem_idx_ >= (*slices_)[sliceIdx_].span.size()){
                ++sliceIdx_;
                elem_idx_ = 0;
            }
            return *this;
        }

        Iterator operator++(int){
            Iterator tmp = *this;
            ++(*this);
            return tmp;
        }

        bool operator==(const Iterator& other) const{
            return slices_ == other.slices_ &&
                sliceIdx_ == other.sliceIdx_ &&
                elem_idx_ == other.elem_idx_;
        }

        bool operator!=(const Iterator& other) const{
            return !(*this == other);
        }
    };

    Iterator begin() const{ return Iterator(&slices_,0,0); }
    Iterator end() const{ return Iterator(&slices_,slices_.size(),0); }

	void add(std::span<T> array){
		if(array.empty()){
			return;
		}
		slices_.push_back({array,totalSize_});
		totalSize_ += array.size();
	}

    T& operator[](size_t index){
        if(index >= totalSize_){
            throw std::out_of_range("Index out of range");
        }
        auto it = std::upper_bound(
            slices_.begin(),slices_.end(),index,
            [](size_t val,const Slice& s){ return val < s.offset; }
        );
        --it;
        return it->span[index - it->offset];
    }

    const T& operator[](size_t index) const{
        return const_cast<CombinedArrayView*>(this)->operator[](index);
    }

    size_t size() const{ return totalSize_; }
};
