#pragma once

/**
 * @file EnemyAIComponent.h
 * @brief Enemyの簡易AIを管理するComponent
 */

#include <vector>

#include "Component.h"
#include "GridPosition.h"

class GameObject;

/**
 * @brief Enemyの現在行動状態
 */
enum class EnemyActionState
{
	// 行動開始可能
	Ready,

	// 移動Animation中
	Moving,

	// 攻撃Animation中
	Attacking,

	// 今Turnの行動終了
	Finished
};

// AIの意図。移動中・攻撃中などの実行状態とは別に保持する。
enum class EnemyAIState
{
	Idle,
	Patrol,
	Chase,
	Attack,
	Search,
	Return,
	Dead
};

struct EnemyAIParameter
{
	int VisionRange = 5;
	int TerritoryRange = 5;
	int ChaseRange = 8;
	int AttackRange = 1;
};

/**
 * @brief Enemy AI Component
 *
 * @details
 * 最も近いPlayerをターゲットとして、
 * Agilityの範囲内で接近・攻撃する。
 *
 * 移動はTransformを時間補間し、
 * 見た目上滑らかに1Gridずつ移動する。
 */
class EnemyAIComponent :
	public Component
{
public:

	EnemyAIComponent() = default;
	~EnemyAIComponent() override = default;

	//====================
	// Lifecycle
	//====================

	void Initialize() override;
	void Finalize() override;

	void Update(
		uint64_t delta) override;

	void Draw() override;

	//====================
	// Action
	//====================

	/**
	 * @brief 現在位置の周囲をGridから調べ、自分の1ターンを開始する。
	 */
	bool Act();

	void SetParameter(const EnemyAIParameter& parameter)
	{
		m_Parameter = parameter;
	}

	/**
	 * @brief 次のEnemyTurn用に状態を初期化する
	 */
	void ResetAction();

	bool IsActionFinished() const
	{
		return
			m_ActionState ==
			EnemyActionState::Finished;
	}

	bool IsMoving() const
	{
		return
			m_ActionState ==
			EnemyActionState::Moving;
	}

	bool IsAttacking() const
	{
		return
			m_ActionState ==
			EnemyActionState::Attacking;
	}

	//====================
	// Debug
	//====================

	void DrawDebugUI() override;

	const char* GetComponentName() const override
	{
		return "EnemyAIComponent";
	}

private:
	GameObject* FindVisibleHostile() const;
	bool TryMoveToward(const GridPosition& goal, int stopRange, int leash);
	bool TryPatrolStep();
	void FinishTurn();
	//====================
	// Movement
	//====================

	/**
	 * @brief 1マス分の移動Animationを開始する
	 */
	bool BeginMove(
		const GridPosition& nextPosition);

	/**
	 * @brief 移動Animation更新
	 */
	void UpdateMovement(
		uint64_t delta);

	/**
	 * @brief 次の移動または攻撃を判断する
	 */
	void ContinueAction();

	//====================
	// Attack
	//====================

	bool IsAdjacent(
		GameObject* player) const;

	bool TryAttack(
		GameObject* player);

private:

	/**
	 * @brief 現在の行動状態
	 */
	EnemyActionState m_ActionState =
		EnemyActionState::Ready;

	/**
	 * @brief 現在狙っているPlayer
	 *
	 * GameObjectManagerが所有するため非所有。
	 * Enemyの1Turn中のみ使用する。
	 */
	GameObject* m_Target =
		nullptr;

	/**
	 * @brief 今Turnで残っている移動回数
	 */
	int m_RemainingMovePoints =
		0;

	/**
	 * @brief 現在向かっている次のGrid
	 */
	GridPosition m_NextGridPosition{};

	/**
	 * @brief 1秒あたりのWorld移動速度
	 */
	float m_MoveSpeed =
		10.0f;

	EnemyAIParameter m_Parameter{};
	EnemyAIState m_Behavior = EnemyAIState::Idle;
	GridPosition m_Home{};
	GridPosition m_LastKnownTarget{};
	bool m_HasLastKnownTarget = false;
	bool m_Returning = false;
	int m_PatrolDirection = 0;
	bool m_WaitBeforePatrol = true;
};