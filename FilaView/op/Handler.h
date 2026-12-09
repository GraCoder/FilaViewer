#pragma once

#include <string_view>
#include <string>

namespace fv {

class FTWin;

class Handler
{
public:
  virtual ~Handler() = default;

  virtual std::string_view name() const = 0;
  virtual int handle(FTWin &win, const std::string_view &command) = 0;
};

class AddShapeHandler : public Handler
{
public:
  explicit AddShapeHandler(std::string_view name)
    : _name(name)
  {
  }

  std::string_view name() const override { return _name; }
  int handle(FTWin &win, const std::string_view &command) override;

private:
  std::string _name;
};

class ZoomToHandler : public Handler
{
public:
  std::string_view name() const override { return "ZoomTo"; }
  int handle(FTWin &win, const std::string_view &command) override;
};

class RemoveModelHandler : public Handler
{
public:
  std::string_view name() const override { return "RemoveModel"; }
  int handle(FTWin &win, const std::string_view &command) override;
};

} // namespace fv
