#pragma once

#ifdef FilaViewCore_EXPORTS
#define FILAVIEWCORE_EXPORT __declspec(dllexport)
#else
#define FILAVIEWCORE_EXPORT __declspec(dllimport)
#endif
