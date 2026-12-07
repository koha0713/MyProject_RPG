#include "CharacterAnimationComponent.h"

#include "GameObject.h"
#include "AnimatorComponent.h"
#include "DebugUI.h"

//=====================================================
// Lifecycle
//=====================================================

void CharacterAnimationComponent::Initialize()
{
	// 初期状態はIdle。
	m_State =
		CharacterAnimationState::Idle;

	PlayStateAnimation();
}

void CharacterAnimationComponent::Finalize()
{
}

void CharacterAnimationComponent::Update(
	uint64_t delta)
{
	(void)delta;

	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		return;
	}

	auto* animator =
		owner->GetComponent<
		AnimatorComponent>();

	if (!animator)
	{
		return;
	}

	if (m_State == CharacterAnimationState::Hit)
	{
		// 被弾に入る前の移動・待機状態を再開する。
		if (animator->IsAnimationFinished())
		{
			ChangeState(m_BeforeHit);
		}
		return;
	}

	//=================================================
	// Attack終了判定
	//=================================================
	//
	// Attackは非Loop再生。
	//
	// 再生終了後は自動的にIdleへ戻す。
	//

	if (m_State ==
		CharacterAnimationState::Attack)
	{
		if (animator->
			IsAnimationFinished())
		{
			ChangeState(
				CharacterAnimationState::Idle);
		}

		return;
	}

	//=================================================
	// Custom Action
	//=================================================
	//
	// 職業固有Component側がAnimation遷移を管理する。
	//
	// そのためCharacterAnimationComponent側では
	// 自動的にIdleへ戻さない。
	//=================================================

	if (m_State ==
		CharacterAnimationState::CustomAction)
	{
		return;
	}

	//=================================================
	// Dead
	//=================================================
	//
	// Death Animation終了後もIdleには戻さない。
	//

	if (m_State ==
		CharacterAnimationState::Dead)
	{
		return;
	}
}

void CharacterAnimationComponent::Draw()
{
}

//=====================================================
// State
//=====================================================

void CharacterAnimationComponent::ChangeState(
	CharacterAnimationState state)
{
	// 死亡後は他Stateへ戻さない。
	if (m_State ==
		CharacterAnimationState::Dead &&
		state !=
		CharacterAnimationState::Dead)
	{
		return;
	}

	// 同じStateなら再生し直さない。
	if (m_State ==
		state)
	{
		return;
	}

	m_State =
		state;

	PlayStateAnimation();
}

//=====================================================
// Custom Animation
//=====================================================

void CharacterAnimationComponent::
PlayCustomAnimation(
	AnimationID id,
	bool loop,
	float blendTime)
{
	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		return;
	}

	auto* animator =
		owner->GetComponent<
		AnimatorComponent>();

	if (!animator)
	{
		return;
	}

	m_State =
		CharacterAnimationState::
		CustomAction;

	animator->PlayAnimation(
		id,
		loop,
		blendTime);
}

//=====================================================
// Animation Finished
//=====================================================

bool CharacterAnimationComponent::
IsCurrentAnimationFinished() const
{
	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		return true;
	}

	auto* animator =
		owner->GetComponent<
		AnimatorComponent>();

	if (!animator)
	{
		return true;
	}

	return animator->
		IsAnimationFinished();
}

//=====================================================
// Return Idle
//=====================================================

void CharacterAnimationComponent::
ReturnToIdle()
{
	// CustomActionからIdleへ変更するので、
	// ChangeState()によってIdle Animationが再生される。
	ChangeState(
		CharacterAnimationState::Idle);
}

//=====================================================
// Animation
//=====================================================

void CharacterAnimationComponent::
PlayStateAnimation()
{
	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		return;
	}

	auto* animator =
		owner->GetComponent<
		AnimatorComponent>();

	if (!animator)
	{
		return;
	}

	switch (m_State)
	{
	case CharacterAnimationState::Idle:

		animator->PlayAnimation(
			m_IdleAnimation,
			true,
			0.15f);

		break;

	case CharacterAnimationState::Move:

		animator->PlayAnimation(
			m_MoveAnimation,
			true,
			0.15f);

		break;

	case CharacterAnimationState::Attack:
		// クリップがなければ、攻撃状態のまま敵ターンを止めない。
		if (!animator->PlayAnimation(m_AttackAnimation, false, 0.10f))
		{
			ReturnToIdle();
		}
		break;

	case CharacterAnimationState::Dead:

		animator->PlayAnimation(
			m_DeathAnimation,
			false,
			0.15f);

		break;

	case CharacterAnimationState::Chase:
		animator->PlayAnimation(m_ChaseAnimation, true, 0.15f);
		break;

	case CharacterAnimationState::Hit:
		animator->PlayAnimation(m_HitAnimation, false, 0.05f);
		break;

	default:
		break;
	}
}

//=====================================================
// Debug
//=====================================================

void CharacterAnimationComponent::DrawDebugUI()
{
	ImGui::Text(
		"State: %s",
		GetStateName(
			m_State));

	ImGui::Text(
		"Idle ID: %d",
		static_cast<int>(
			m_IdleAnimation));

	ImGui::Text(
		"Move ID: %d",
		static_cast<int>(
			m_MoveAnimation));

	ImGui::Text(
		"Attack ID: %d",
		static_cast<int>(
			m_AttackAnimation));

	ImGui::Text(
		"Death ID: %d",
		static_cast<int>(
			m_DeathAnimation));
}

//=====================================================
// State Name
//=====================================================

const char*
CharacterAnimationComponent::GetStateName(
	CharacterAnimationState state)
{
	switch (state)
	{
	case CharacterAnimationState::Idle:
		return "Idle";

	case CharacterAnimationState::Move:
		return "Move";

	case CharacterAnimationState::Attack:
		return "Attack";

	case CharacterAnimationState::CustomAction:
		return "CustomAction";

	case CharacterAnimationState::Dead:
		return "Dead";

	case CharacterAnimationState::Chase: 
		return "Chase";

	case CharacterAnimationState::Hit:   
		return "Hit";

	default:
		break;
	}

	return "Unknown";
}

void CharacterAnimationComponent::PlayHitReaction()
{
	// 攻撃やスキル演出の途中では、現在の演出を優先する。
	if (m_State != CharacterAnimationState::Idle &&
		m_State != CharacterAnimationState::Move &&
		m_State != CharacterAnimationState::Chase)
	{
		return;
	}

	auto* owner = GetOwner();
	auto* animator = owner ? owner->GetComponent<AnimatorComponent>() : nullptr;
	if (!animator || !animator->HasAnimation(m_HitAnimation))
	{
		return;
	}

	m_BeforeHit = m_State;
	ChangeState(CharacterAnimationState::Hit);
}

bool CharacterAnimationComponent::IsDeathAnimationFinished() const
{
	if (m_State != CharacterAnimationState::Dead)
	{
		return false;
	}

	auto* owner = GetOwner();
	const auto* animator =
		owner ? owner->GetComponent<AnimatorComponent>() : nullptr;

	// 死亡クリップがないモデルも、削除と討伐通知へ進める。
	return !animator ||
		animator->GetCurrentAnimation() != m_DeathAnimation ||
		animator->IsAnimationFinished();
}