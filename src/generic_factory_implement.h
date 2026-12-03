#pragma once

/**
 * Macros with boilerplate code for implement the framework for generic_factory<T>
 */

// Implement mandatory generic factory functions in the header
#define IMPLEMENT_GENERIC_FACTORY_HEADER( T, load_func ) \
    static void load_func( const JsonObject &jo, const std::string &src ); \
    void load( const JsonObject &jo, const std::string &src );             \
    static void check_consistency();                                       \
    void check() const;                                                    \
    static void finalize_all();                                            \
    void finalize();                                                       \
    static auto get_all() -> const std::vector<T> &;                       \
    static void reset();

#define IMPLEMENT_GENERIC_FACTORY_CHECK_FALSE( T, factory ) void T::check() const {}

#define IMPLEMENT_GENERIC_FACTORY_CHECK_TRUE( T, factory )

#define IMPLEMENT_GENERIC_FACTORY_FINALIZE_FALSE( T, factory ) void T::finalize() {}

#define IMPLEMENT_GENERIC_FACTORY_FINALIZE_TRUE( T, factory )

// Implement mandatory generic factory functions
#define IMPLEMENT_GENERIC_FACTORY( T, factory, load_func, has_check, has_finalize )      \
    void T::load_func( const JsonObject &jo, const std::string &src ) \
    {                                                                         \
        (factory).load( jo, src);                                             \
    }                                                                         \
    void T::finalize_all()                                                    \
    {                                                                         \
        (factory).finalize();                                                 \
    }                                                                         \
    void T::check_consistency()                                               \
    {                                                                         \
        (factory).check();                                                    \
    }                                                                         \
    const std::vector<T> &T::get_all()                                        \
    {                                                                         \
        return (factory).get_all();                                           \
    }                                                                         \
    void T::reset()                                                           \
    {                                                                         \
        (factory).reset();                                                    \
    }                                                                         \
    IMPLEMENT_GENERIC_FACTORY_FINALIZE_##has_finalize( T, factory )           \
    IMPLEMENT_GENERIC_FACTORY_CHECK_##has_check( T, factory )                 \
    IMPLEMENT_STRING_AND_INT_IDS( T, factory )

