#pragma once

#include <stdexcept>
#include <string>

namespace eh {

/// Base class for all errors raised by Event Horizon.
class Error : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

/// Raised when user-supplied data (bodies, scenario parameters) is invalid.
class ValidationError : public Error {
public:
    using Error::Error;
};

/// Raised when reading or writing a file fails.
class IoError : public Error {
public:
    using Error::Error;
};

}  // namespace eh
