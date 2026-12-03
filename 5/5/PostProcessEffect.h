#ifndef POST_PROCESS_EFFECT_HPP
#define POST_PROCESS_EFFECT_HPP

#include <string>
#include <cstdint>
#include <cstring>

enum class PostProcessSlot
{
	BeforeTonemapping,
	ReplacingTonemapper,
	AfterTonemapping
};

class PostProcessEffect
{
public:
	virtual ~PostProcessEffect() = default;

	virtual PostProcessSlot Slot() const = 0;
	virtual const std::string& ShaderPath() const = 0;

	virtual uint32_t ParamsSize() const = 0;
	virtual void WriteParams(void* dst) const = 0;

	std::string Name;
	int Priority = 0;
	bool Enabled = true;
};

template<class TParams>
class TypedPostProcessEffect : public PostProcessEffect
{
	static_assert(sizeof(TParams) % 16 == 0, "Post effect params must be padded to 16 bytes");

public:
	TypedPostProcessEffect(std::string name, std::string shaderPath, PostProcessSlot slot)
		: _shaderPath(std::move(shaderPath)), _slot(slot)
	{
		Name = std::move(name);
	}

	PostProcessSlot Slot() const override { return _slot; }
	const std::string& ShaderPath() const override { return _shaderPath; }

	uint32_t ParamsSize() const override { return (uint32_t)sizeof(TParams); }

	void WriteParams(void* dst) const override
	{
		TParams p = BuildParams();
		std::memcpy(dst, &p, sizeof(TParams));
	}

protected:
	virtual TParams BuildParams() const = 0;

private:
	std::string _shaderPath;
	PostProcessSlot _slot;
};

#endif // !POST_PROCESS_EFFECT_HPP
