#pragma once

// A reference to a callable that lives somewhere else (the caller's lambda): two pointers, never an allocation, unlike
// std::function, which keeps what does not fit its small buffer on the heap. It is valid while the callable is.

#include <type_traits>
#include <utility>

namespace mdp {

template<class Signature>
class function_ref;

template<class R, class... Args>
class function_ref<R(Args...)>
{
public:
    function_ref() = default;
    // NOLINTNEXTLINE(misc-explicit-constructor,cppcoreguidelines-explicit-constructor): nullptr is the empty reference
    function_ref(std::nullptr_t) {}

    // A view of the caller's callable: a lambda is passed where a function_ref is asked for, and the callable is only
    // called, never moved.
    // NOLINTBEGIN(misc-explicit-constructor,cppcoreguidelines-explicit-constructor,cppcoreguidelines-missing-std-forward)
    // NOLINTBEGIN(cppcoreguidelines-pro-type-const-cast)
    template<class F>
        requires(!std::is_same_v<std::remove_cvref_t<F>, function_ref> && std::is_invocable_r_v<R, F&, Args...>)
    // cppcheck-suppress noExplicitConstructor ; see above
    function_ref(F&& f) :
        object_(const_cast<void*>(static_cast<const void*>(&f))), call_([](void* o, Args... args) -> R {
            return (*static_cast<std::remove_reference_t<F>*>(o))(std::forward<Args>(args)...);
        })
    {
    }
    // NOLINTEND(cppcoreguidelines-pro-type-const-cast)
    // NOLINTEND(misc-explicit-constructor,cppcoreguidelines-explicit-constructor,cppcoreguidelines-missing-std-forward)

    R operator()(Args... args) const { return call_(object_, std::forward<Args>(args)...); }
    explicit operator bool() const { return call_ != nullptr; }

private:
    void* object_ = nullptr;
    R (*call_)(void*, Args...) = nullptr;
};

} // namespace mdp
