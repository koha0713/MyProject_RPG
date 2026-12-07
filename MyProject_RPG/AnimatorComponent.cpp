#include "AnimatorComponent.h"

#include <algorithm>
#include <cctype>

#include "ModelLoader.h"
#include "DebugUI.h"
#include "GameObject.h"
#include "ModelComponent.h"
#include <cmath>

namespace
{
	/**
	 * @brief Vector3線形補間
	 */
	Vector3 LerpVector3(
		const Vector3& a,
		const Vector3& b,
		float t)
	{
		return Vector3(
			a.x + (b.x - a.x) * t,
			a.y + (b.y - a.y) * t,
			a.z + (b.z - a.z) * t);
	}

	/**
	 * @brief Quaternion球面線形補間
	 */
	Quaternion SlerpQuaternion(
		const Quaternion& a,
		const Quaternion& b,
		float t)
	{
		using namespace DirectX;

		const XMVECTOR qa =
			XMLoadFloat4(&a);

		const XMVECTOR qb =
			XMLoadFloat4(&b);

		const XMVECTOR resultVector =
			XMQuaternionNormalize(
				XMQuaternionSlerp(
					qa,
					qb,
					t));

		Quaternion result;

		XMStoreFloat4(
			&result,
			resultVector);

		return result;
	}

	/**
	 * @brief Transform Matrixを分解
	 */
	void DecomposeTransform(
		const Matrix4x4& matrix,
		Vector3& scale,
		Quaternion& rotation,
		Vector3& translation)
	{
		using namespace DirectX;

		XMVECTOR xmScale;
		XMVECTOR xmRotation;
		XMVECTOR xmTranslation;

		const XMMATRIX xmMatrix =
			XMLoadFloat4x4(
				&matrix);

		if (!XMMatrixDecompose(
			&xmScale,
			&xmRotation,
			&xmTranslation,
			xmMatrix))
		{
			// 分解失敗時の安全な初期値
			scale =
				Vector3(
					1.0f,
					1.0f,
					1.0f);

			rotation =
				Quaternion(
					0.0f,
					0.0f,
					0.0f,
					1.0f);

			translation =
				Vector3(
					0.0f,
					0.0f,
					0.0f);

			return;
		}

		XMStoreFloat3(
			&scale,
			xmScale);

		XMStoreFloat4(
			&rotation,
			xmRotation);

		XMStoreFloat3(
			&translation,
			xmTranslation);
	}
}

//=====================================================
// Component
//=====================================================

void AnimatorComponent::Initialize()
{
}

void AnimatorComponent::Finalize()
{
	m_Animations.clear();

	m_CurrentAnimation =
		AnimationID::None;

	m_CurrentTime = 0.0;

	m_Playing = false;
	m_Paused = false;
}

void AnimatorComponent::Update(
	uint64_t delta)
{
	if (!m_Playing ||
		m_Paused)
	{
		return;
	}

	//=================================================
	// delta → 秒
	//=================================================

	const double deltaSeconds =
		static_cast<double>(delta) /
		1'000'000.0;

	// 現在Animation
	UpdateAnimationTime(
		deltaSeconds);

	// Blend元Animationも進める
	UpdatePreviousAnimationTime(
		deltaSeconds);

	// Blend率更新
	UpdateBlend(
		static_cast<float>(
			deltaSeconds));

	// Skeleton Pose生成
	UpdateBonePose();
}

void AnimatorComponent::Draw()
{
	// Animator自身は描画しない
}

//=====================================================
// Animation登録
//=====================================================

bool AnimatorComponent::SetAnimation(
	AnimationID id,
	const std::string& filePath)
{
	if (id == AnimationID::None ||
		filePath.empty())
	{
		return false;
	}

	//====================
	// Animation読込
	//====================

	std::vector<AnimationClip> clips;

	if (!ModelLoader::LoadAnimations(
		filePath,
		clips))
	{
		return false;
	}

	//====================
	// IDに対応するClip検索
	//====================

	const AnimationClip* clip =
		FindClip(
			id,
			clips);

	if (!clip)
	{
		return false;
	}

	// ClipをAnimator固有の登録Tableへコピー
	m_Animations[id] =
		*clip;

	return true;
}

//=====================================================
// Play
//=====================================================

bool AnimatorComponent::PlayAnimation(
	AnimationID id,
	bool loop,
	float blendDuration)
{
	const auto it =
		m_Animations.find(
			id);

	if (it ==
		m_Animations.end())
	{
		return false;
	}

	// 同じアニメーションを指定した場合
	if (m_CurrentAnimation == id &&
		m_Playing)
	{
		return true;
	}

	// Animationブレンドの設定
	if (m_CurrentAnimation !=
		AnimationID::None &&
		m_Playing &&
		blendDuration > 0.0f)
	{
		m_PreviousAnimation =
			m_CurrentAnimation;

		m_PreviousTime =
			m_CurrentTime;

		m_IsBlending =
			true;

		m_BlendTime =
			0.0f;

		m_BlendDuration =
			blendDuration;
	}
	else
	{
		m_PreviousAnimation =
			AnimationID::None;

		m_PreviousTime =
			0.0;

		m_IsBlending =
			false;

		m_BlendTime =
			0.0f;
	}

	m_CurrentAnimation =
		id;

	m_CurrentTime =
		0.0;

	m_Loop =
		loop;

	m_Playing =
		true;

	m_Paused =
		false;

	return true;
}

void AnimatorComponent::StopAnimation()
{
	m_CurrentAnimation =
		AnimationID::None;

	m_CurrentTime =
		0.0;

	m_Playing =
		false;

	m_Paused =
		false;
}

//=====================================================
// Current Clip
//=====================================================

const AnimationClip*
AnimatorComponent::GetCurrentClip() const
{
	const auto it =
		m_Animations.find(
			m_CurrentAnimation);

	if (it ==
		m_Animations.end())
	{
		return nullptr;
	}

	return &it->second;
}

//=====================================================
// Animation検索
//=====================================================
const AnimationClip*
AnimatorComponent::FindClip(
	AnimationID id,
	const std::vector<AnimationClip>& clips) const
{
	const std::string targetName =
		GetAnimationName(
			id);

	if (targetName.empty())
	{
		return nullptr;
	}

	//=================================================
	// 小文字変換
	//=================================================
	// FBX Exporterによる大文字小文字の差異には
	// 対応しつつ、文字列そのものは完全一致で判定する。
	//=================================================

	auto toLower =
		[](std::string text)
		{
			std::transform(
				text.begin(),
				text.end(),
				text.begin(),
				[](unsigned char c)
				{
					return static_cast<char>(
						std::tolower(c));
				});

			return text;
		};

	const std::string targetLower =
		toLower(
			targetName);

	//=================================================
	// Animation検索
	//=================================================

	for (const auto& clip :
		clips)
	{
		std::string clipName =
			clip.Name;

		//=============================================
		// FBX Prefixを除去
		//=============================================
		//
		// FBXによって、
		//
		// CharacterArmature|Walk
		//
		// のようにArmature名が付く場合がある。
		//
		// 最後の'|'より後ろを
		// 実際のAnimation名として扱う。
		//=============================================

		const size_t separatorPosition =
			clipName.find_last_of(
				'|');

		if (separatorPosition !=
			std::string::npos)
		{
			clipName =
				clipName.substr(
					separatorPosition + 1);
		}

		const std::string clipLower =
			toLower(
				clipName);

		//=============================================
		// 完全一致
		//=============================================
		//
		// AttackとAttackFast等を
		// 誤認しないため部分一致は使用しない。
		//=============================================

		if (clipLower ==
			targetLower)
		{
			return &clip;
		}
	}

	return nullptr;
}

//=====================================================
// AnimationID名称
//=====================================================
const char*
AnimatorComponent::GetAnimationName(
	AnimationID id)
{
	switch (id)
	{
		//=================================================
		// Idle
		//=================================================

	case AnimationID::Idle:
		return "Idle";

	case AnimationID::IdleAttacking:
		return "Idle_Attacking";

	case AnimationID::IdleWeapon:
		return "Idle_Weapon";

		//=================================================
		// Locomotion
		//=================================================

	case AnimationID::Walk:
		return "Walk";

	case AnimationID::Run:
		return "Run";

	case AnimationID::RunWeapon:
		return "Run_Weapon";

		//=================================================
		// Attack
		//=================================================

	case AnimationID::Attack:
		return "Attack";

	case AnimationID::Attack2:
		return "Attack2";

	case AnimationID::Attack3:
		return "Attack3";

	case AnimationID::AttackFast:
		return "AttackFast";

	case AnimationID::Punch:
		return "Punch";

		//=================================================
		// Action
		//=================================================

	case AnimationID::PickUp:
		return "PickUp";

	case AnimationID::Roll:
		return "Roll";

		//=================================================
		// Damage / Death
		//=================================================

	case AnimationID::Damage:

		// FBX側で統一した名称に合わせる。
		return "RecieveHit";

	case AnimationID::Damage2:

		// 戦闘時Damage。
		return "RecieveHit_2";

	case AnimationID::Death:
		return "Death";

		//=================================================
		// Enemy固有のアニメーション
		//=================================================
		// FBX内のクリップ名へ変換する。
	case AnimationID::BiteFront:  return "Bite_Front";
	case AnimationID::Weapon:     return "Weapon";
	case AnimationID::Headbutt:   return "Headbutt";
	case AnimationID::FlyingIdle: return "Flying_Idle";
	case AnimationID::FastFlying: return "Fast_Flying";
	case AnimationID::HitRecieve: return "HitRecieve";
	case AnimationID::HitReact:   return "HitReact";

		//=================================================
		// Legacy
		//=================================================

	case AnimationID::Mixamo:
		return "mixamo.com";

	case AnimationID::None:
	default:
		break;
	}

	return "";
}

Vector3 AnimatorComponent::SamplePosition(
	const BoneAnimation& animation,
	double time,
	const Vector3& defaultValue) const
{
	const auto& keys =
		animation.PositionKeys;

	if (keys.empty())
	{
		return defaultValue;
	}

	if (keys.size() == 1)
	{
		return keys[0].Value;
	}

	if (time <= keys.front().Time)
	{
		return keys.front().Value;
	}

	if (time >= keys.back().Time)
	{
		return keys.back().Value;
	}

	for (size_t i = 0;
		i + 1 < keys.size();
		++i)
	{
		const auto& current =
			keys[i];

		const auto& next =
			keys[i + 1];

		if (time < next.Time)
		{
			const double duration =
				next.Time -
				current.Time;

			if (duration <= 0.0)
			{
				return current.Value;
			}

			const float t =
				static_cast<float>(
					(time - current.Time) /
					duration);

			return LerpVector3(
				current.Value,
				next.Value,
				t);
		}
	}

	return keys.back().Value;
}

Vector3 AnimatorComponent::SampleScale(
	const BoneAnimation& animation,
	double time,
	const Vector3& defaultValue) const
{
	const auto& keys =
		animation.ScaleKeys;

	if (keys.empty())
	{
		return defaultValue;
	}

	if (keys.size() == 1)
	{
		return keys[0].Value;
	}

	if (time <= keys.front().Time)
	{
		return keys.front().Value;
	}

	if (time >= keys.back().Time)
	{
		return keys.back().Value;
	}

	for (size_t i = 0;
		i + 1 < keys.size();
		++i)
	{
		const auto& current =
			keys[i];

		const auto& next =
			keys[i + 1];

		if (time < next.Time)
		{
			const double duration =
				next.Time -
				current.Time;

			if (duration <= 0.0)
			{
				return current.Value;
			}

			const float t =
				static_cast<float>(
					(time - current.Time) /
					duration);

			return LerpVector3(
				current.Value,
				next.Value,
				t);
		}
	}

	return keys.back().Value;
}

Quaternion AnimatorComponent::SampleRotation(
	const BoneAnimation& animation,
	double time,
	const Quaternion& defaultValue) const
{
	const auto& keys =
		animation.RotationKeys;

	if (keys.empty())
	{
		return defaultValue;
	}

	if (keys.size() == 1)
	{
		return keys[0].Value;
	}

	if (time <= keys.front().Time)
	{
		return keys.front().Value;
	}

	if (time >= keys.back().Time)
	{
		return keys.back().Value;
	}

	for (size_t i = 0;
		i + 1 < keys.size();
		++i)
	{
		const auto& current =
			keys[i];

		const auto& next =
			keys[i + 1];

		if (time < next.Time)
		{
			const double duration =
				next.Time -
				current.Time;

			if (duration <= 0.0)
			{
				return current.Value;
			}

			const float t =
				static_cast<float>(
					(time - current.Time) /
					duration);

			return SlerpQuaternion(
				current.Value,
				next.Value,
				t);
		}
	}

	return keys.back().Value;
}

const BoneAnimation*
AnimatorComponent::FindBoneAnimation(
	const AnimationClip& clip,
	const std::string& boneName) const
{
	for (const auto& animation :
		clip.BoneAnimations)
	{
		if (animation.BoneName ==
			boneName)
		{
			return &animation;
		}
	}

	return nullptr;
}

void AnimatorComponent::UpdateAnimationTime(
	double deltaSeconds)
{
	if (!m_Playing ||
		m_Paused)
	{
		return;
	}

	const AnimationClip* clip =
		GetCurrentClip();

	if (!clip)
	{
		return;
	}

	if (clip->Duration <= 0.0)
	{
		return;
	}

	// FBXによって0の場合があるためフォールバック
	const double ticksPerSecond =
		clip->TicksPerSecond > 0.0
		? clip->TicksPerSecond
		: 30.0;

	m_CurrentTime +=
		deltaSeconds *
		ticksPerSecond *
		static_cast<double>(
			m_Speed);

	//====================
	// Loop
	//====================

	if (m_Loop)
	{
		m_CurrentTime =
			std::fmod(
				m_CurrentTime,
				clip->Duration);

		// 負のSpeedにも一応対応
		if (m_CurrentTime < 0.0)
		{
			m_CurrentTime +=
				clip->Duration;
		}
	}
	else
	{
		if (m_CurrentTime >=
			clip->Duration)
		{
			m_CurrentTime =
				clip->Duration;

			m_Playing =
				false;
		}
		else if (m_CurrentTime < 0.0)
		{
			m_CurrentTime = 0.0;

			m_Playing =
				false;
		}
	}
}

void AnimatorComponent::UpdateBonePose()
{
	//====================
	// ModelComponent
	//====================

	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		return;
	}

	ModelComponent* modelComponent =
		owner->
		GetComponent<ModelComponent>();

	if (!modelComponent)
	{
		return;
	}

	const auto model =
		modelComponent->
		GetModel();

	if (!model)
	{
		return;
	}

	const AnimationClip* clip =
		GetCurrentClip();

	if (!clip)
	{
		return;
	}

	const SkeletonData& skeleton =
		model->GetSkeleton();

	const size_t boneCount =
		skeleton.Bones.size();

	if (boneCount == 0)
	{
		return;
	}

	//====================
	// Matrix領域確保
	//====================

	m_GlobalBoneMatrices.resize(
		boneCount);

	m_FinalBoneMatrices.resize(
		boneCount);

	//=================================================
	// Bone計算
	//=================================================
	//
	// BuildSkeleton()では親→子の順にBonesへ追加しているため、
	// 0から順番に処理すれば親GlobalMatrixが既に計算済みになる。
	//

	for (size_t boneIndex = 0;
		boneIndex < boneCount;
		++boneIndex)
	{
		const BoneData& bone =
			skeleton.Bones[
				boneIndex];

		//====================
		// Bind Pose
		//====================
		Vector3 defaultScale;
		Quaternion defaultRotation;
		Vector3 defaultPosition;

		DecomposeTransform(
			bone.LocalTransform,
			defaultScale,
			defaultRotation,
			defaultPosition);

		//====================
		// Current Pose
		//====================
		Vector3 position =
			defaultPosition;

		Quaternion rotation =
			defaultRotation;

		Vector3 scale =
			defaultScale;

		const BoneAnimation*
			currentBoneAnimation =
			FindBoneAnimation(
				*clip,
				bone.Name);

		if (currentBoneAnimation)
		{
			position =
				SamplePosition(
					*currentBoneAnimation,
					m_CurrentTime,
					defaultPosition);

			rotation =
				SampleRotation(
					*currentBoneAnimation,
					m_CurrentTime,
					defaultRotation);

			scale =
				SampleScale(
					*currentBoneAnimation,
					m_CurrentTime,
					defaultScale);
		}

		//====================
		// Animation Blend
		//====================

		if (m_IsBlending)
		{
			const AnimationClip* previousClip =
				GetPreviousClip();

			if (previousClip)
			{
				Vector3 previousPosition =
					defaultPosition;

				Quaternion previousRotation =
					defaultRotation;

				Vector3 previousScale =
					defaultScale;

				const BoneAnimation*
					previousBoneAnimation =
					FindBoneAnimation(
						*previousClip,
						bone.Name);

				if (previousBoneAnimation)
				{
					previousPosition =
						SamplePosition(
							*previousBoneAnimation,
							m_PreviousTime,
							defaultPosition);

					previousRotation =
						SampleRotation(
							*previousBoneAnimation,
							m_PreviousTime,
							defaultRotation);

					previousScale =
						SampleScale(
							*previousBoneAnimation,
							m_PreviousTime,
							defaultScale);
				}

				const float blendFactor =
					m_BlendDuration > 0.0f
					? std::clamp(
						m_BlendTime /
						m_BlendDuration,
						0.0f,
						1.0f)
					: 1.0f;

				position =
					LerpVector3(
						previousPosition,
						position,
						blendFactor);

				rotation =
					SlerpQuaternion(
						previousRotation,
						rotation,
						blendFactor);

				scale =
					LerpVector3(
						previousScale,
						scale,
						blendFactor);
			}
		}

		//====================
		// Local Transform
		//====================

		const Matrix4x4 localMatrix =
			Matrix4x4::CreateScale(
				scale) *
			Matrix4x4::CreateFromQuaternion(
				rotation) *
			Matrix4x4::CreateTranslation(
				position);

		//====================
		// Global Transform
		//====================

		if (bone.ParentIndex < 0)
		{
			m_GlobalBoneMatrices[
				boneIndex] =
				localMatrix;
		}
		else
		{
			const size_t parentIndex =
				static_cast<size_t>(
					bone.ParentIndex);

			m_GlobalBoneMatrices[
				boneIndex] =
				localMatrix *
					m_GlobalBoneMatrices[
						parentIndex];
		}

		//====================
		// Skinning Matrix
		//====================

		m_FinalBoneMatrices[
			boneIndex] =
			bone.OffsetMatrix *
				m_GlobalBoneMatrices[
					boneIndex] *
				skeleton.GlobalInverseTransform;
	}
}

void AnimatorComponent::
UpdatePreviousAnimationTime(
	double deltaSeconds)
{
	if (!m_IsBlending)
	{
		return;
	}

	const AnimationClip* clip =
		GetPreviousClip();

	if (!clip ||
		clip->Duration <= 0.0)
	{
		return;
	}

	const double ticksPerSecond =
		clip->TicksPerSecond > 0.0
		? clip->TicksPerSecond
		: 30.0;

	m_PreviousTime +=
		deltaSeconds *
		ticksPerSecond *
		static_cast<double>(
			m_Speed);

	// Blend元は基本Loop扱いで問題ない
	m_PreviousTime =
		std::fmod(
			m_PreviousTime,
			clip->Duration);

	if (m_PreviousTime < 0.0)
	{
		m_PreviousTime +=
			clip->Duration;
	}
}

void AnimatorComponent::UpdateBlend(
	float deltaSeconds)
{
	if (!m_IsBlending)
	{
		return;
	}

	m_BlendTime +=
		deltaSeconds;

	if (m_BlendDuration <= 0.0f ||
		m_BlendTime >= m_BlendDuration)
	{
		// Blend完了
		m_IsBlending =
			false;

		m_PreviousAnimation =
			AnimationID::None;

		m_PreviousTime =
			0.0;

		m_BlendTime =
			0.0f;
	}
}

bool AnimatorComponent::SetAnimations(
	const std::vector<AnimationClip>& clips)
{
	if (clips.empty())
	{
		return false;
	}

	bool registered =
		false;

	//=================================================
	// 登録対象Animation
	//=================================================
	//
	// すべてのModelが全Animationを持っているとは
	// 限らないため、存在するものだけ登録する。
	//=================================================

	constexpr AnimationID animationIDs[] =
	{
		// Idle
		AnimationID::Idle,
		AnimationID::IdleAttacking,
		AnimationID::IdleWeapon,

		// Locomotion
		AnimationID::Walk,
		AnimationID::Run,
		AnimationID::RunWeapon,

		// Attack
		AnimationID::Attack,
		AnimationID::Attack2,
		AnimationID::Attack3,
		AnimationID::AttackFast,
		AnimationID::Punch,

		// Action
		AnimationID::PickUp,
		AnimationID::Roll,

		// Damage / Death
		AnimationID::Damage,
		AnimationID::Damage2,
		AnimationID::Death,

		// Enemy
		AnimationID::BiteFront,
		AnimationID::Weapon,
		AnimationID::Headbutt,
		AnimationID::FlyingIdle,
		AnimationID::FastFlying,
		AnimationID::HitRecieve,
		AnimationID::HitReact,

		// Legacy
		AnimationID::Mixamo
	};

	for (const AnimationID id :
	animationIDs)
	{
		const AnimationClip* clip =
			FindClip(
				id,
				clips);

		if (!clip)
		{
			// Modelによって存在しないAnimationが
			// あっても問題ない。
			continue;
		}

		m_Animations[id] =
			*clip;

		registered =
			true;
	}

	return registered;
}

const AnimationClip*
AnimatorComponent::GetPreviousClip() const
{
	const auto it =
		m_Animations.find(
			m_PreviousAnimation);

	if (it == m_Animations.end())
	{
		return nullptr;
	}

	return &it->second;
}

//=====================================================
// Animation Finished
//=====================================================

bool AnimatorComponent::IsAnimationFinished() const
{
	// Animationが設定されていない
	if (m_CurrentAnimation ==
		AnimationID::None)
	{
		return true;
	}

	// Loop Animationは終了扱いにしない。
	if (m_Loop)
	{
		return false;
	}

	const AnimationClip* clip =
		GetCurrentClip();

	if (!clip)
	{
		return true;
	}

	// 非Loop AnimationがDurationまで到達したら終了。
	return
		m_CurrentTime >=
		clip->Duration;
}

void AnimatorComponent::DrawDebugUI()
{
	ImGui::Text(
		"Registered Animations: %zu",
		m_Animations.size());

	ImGui::Separator();

	//====================
	// Current Animation
	//====================

	ImGui::Text(
		"Current: %s",
		GetAnimationName(
			m_CurrentAnimation));

	ImGui::Text(
		"Time: %.3f",
		m_CurrentTime);

	ImGui::Checkbox(
		"Paused",
		&m_Paused);

	ImGui::Checkbox(
		"Loop",
		&m_Loop);

	ImGui::DragFloat(
		"Speed",
		&m_Speed,
		0.05f,
		0.0f,
		5.0f);

	ImGui::Separator();

	//====================
	// Registered Clips
	//====================

	for (const auto& [id, clip] :
		m_Animations)
	{
		ImGui::PushID(
			static_cast<int>(id));

		ImGui::Text(
			"%s",
			clip.Name.c_str());

		ImGui::SameLine();

		if (ImGui::Button("Play"))
		{
			PlayAnimation(
				id);
		}

		ImGui::PopID();
	}

	const AnimationClip* clip =
		GetCurrentClip();

	if (clip)
	{
		const double ticksPerSecond =
			clip->TicksPerSecond > 0.0
			? clip->TicksPerSecond
			: 30.0;

		const double currentSeconds =
			m_CurrentTime /
			ticksPerSecond;

		const double durationSeconds =
			clip->Duration /
			ticksPerSecond;

		ImGui::Text(
			"Time(Tick): %.3f / %.3f",
			m_CurrentTime,
			clip->Duration);

		ImGui::Text(
			"Time(Sec): %.3f / %.3f",
			currentSeconds,
			durationSeconds);

		ImGui::Text(
			"Bone Matrices: %zu",
			m_FinalBoneMatrices.size());
	}
}