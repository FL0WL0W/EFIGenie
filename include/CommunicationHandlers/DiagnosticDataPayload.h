#pragma once

#include "Operations/Operation.h"

#include <algorithm>
#include <vector>

namespace EFIGenie
{
    inline constexpr OperationArchitecture::OperationSignature DiagnosticSignature{1, 0};

    inline bool IsLittleEndian()
    {
        const uint16_t value = 1;
        return *reinterpret_cast<const uint8_t *>(&value) == 1;
    }

    template<const OperationArchitecture::Interpreter *Owner>
    inline bool AppendOperationResult(OperationArchitecture::Operation<Owner> operation, std::vector<uint8_t> &response)
    {
        const auto result = operation.template Execute<OperationArchitecture::Variable>();

        const size_t resultSize = result.Size();
        if(resultSize == 0 || result.Type == OperationArchitecture::POINTER)
            return false;

        const size_t offset = response.size();
        response.resize(offset + resultSize);
        const bool isScalar = result.Type >= OperationArchitecture::UINT8
            && result.Type <= OperationArchitecture::DOUBLE;
        if(IsLittleEndian() && isScalar && resultSize > 1)
            std::reverse_copy(result.ValueArray, result.ValueArray + resultSize, response.begin() + offset);
        else
        {
            const uint8_t *resultData = result.Type == OperationArchitecture::BIGOTHER
                ? static_cast<const uint8_t *>(result.POINTERValue)
                : result.ValueArray;
            std::copy(resultData, resultData + resultSize, response.begin() + offset);
        }
        return true;
    }
}
