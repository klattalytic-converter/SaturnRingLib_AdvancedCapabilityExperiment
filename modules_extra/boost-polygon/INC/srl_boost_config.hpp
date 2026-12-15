// Selected by module.mk through BOOST_USER_CONFIG. Not part of Boost.
#ifndef SRL_BOOST_CONFIG_HPP
#define SRL_BOOST_CONFIG_HPP

// SRL builds with -fno-exceptions -fno-rtti and has no threads.
#ifndef BOOST_NO_EXCEPTIONS
#define BOOST_NO_EXCEPTIONS
#endif
#ifndef BOOST_NO_RTTI
#define BOOST_NO_RTTI
#endif
#ifndef BOOST_DISABLE_THREADS
#define BOOST_DISABLE_THREADS
#endif

#endif
