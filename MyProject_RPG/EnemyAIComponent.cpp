#include "EnemyAIComponent.h"

#include <cstdlib>
#include <limits>

#include "GameObject.h"
#include "GridMap.h"
#include "GridPositionComponent.h"
#include "CharacterStatusComponent.h"
#include "CharacterAnimationComponent.h"
#include "TransformComponent.h"
#include "DebugUI.h"

#include "EffectSystem.h"
#include "EffectDefinition.h"
#include "EffectType.h"

#include "AnimatorComponent.h"

#include <algorithm>
#include "CombatFaction.h"
#include "GridPathFinder.h"

namespace
{
	int GridDistance(const GridPosition& a, const GridPosition& b)
	{
		// 既存経路探索と同じ4方向グリッドの距離。
		return std::abs(a.X - b.X) + std::abs(a.Y - b.Y);
	}
}

//=====================================================
// Lifecycle
//=====================================================

void EnemyAIComponent::Initialize()
{
	// CreateEnemy()で確定した出現マスを縄張りの中心にする。
	if (auto* owner = GetOwner())
	{
		if (const auto* grid = owner->GetComponent<GridPositionComponent>())
		{
			m_Home = grid->GetGridPosition();
		}
	}

	m_Behavior = EnemyAIState::Idle;
	m_HasLastKnownTarget = false;
	m_Returning = false;
	m_PatrolDirection = 0;
	m_WaitBeforePatrol = true;
	ResetAction();
}

void EnemyAIComponent::Finalize()
{
	// 記憶している対象座標を破棄する。
	m_HasLastKnownTarget = false;
}

void EnemyAIComponent::Update(uint64_t delta)
{
	auto* owner = GetOwner();
	const auto* status =
		owner ? owner->GetComponent<CharacterStatusComponent>() : nullptr;

	if (!status || status->IsDead())
	{
		if (owner && m_ActionState == EnemyActionState::Moving)
		{
			// 移動途中で死亡した場合は、最後に確定したマスへ戻す。
			auto* grid = owner->GetComponent<GridPositionComponent>();
			auto* transform = owner->GetComponent<TransformComponent>();
			if (grid && grid->GetGridMap() && transform)
			{
				transform->SetPosition(
					grid->GetGridMap()->GridToWorld(grid->GetGridPosition()));
			}
		}

		m_ActionState = EnemyActionState::Finished;
		m_Behavior = EnemyAIState::Dead;
		m_HasLastKnownTarget = false;
		return;
	}

	const auto* animation = owner->GetComponent<CharacterAnimationComponent>();
	if (animation && animation->IsHitReacting())
	{
		// 被弾演出中は移動補間を一時停止する。
		return;
	}

	if (m_ActionState == EnemyActionState::Moving)
	{
		UpdateMovement(delta);
	}
	else if (m_ActionState == EnemyActionState::Attacking &&
		(!animation || !animation->IsAttacking()))
	{
		FinishTurn();
	}
}

void EnemyAIComponent::Draw()
{
}

//=====================================================
// Action
//=====================================================
bool EnemyAIComponent::Act()
{
	if (m_ActionState != EnemyActionState::Ready)
	{
		return false;
	}

	auto* owner = GetOwner();
	const auto* status =
		owner ? owner->GetComponent<CharacterStatusComponent>() : nullptr;

	if (!status || status->IsDead())
	{
		m_ActionState = EnemyActionState::Finished;
		m_Behavior = EnemyAIState::Dead;
		return false;
	}

	m_RemainingMovePoints = status->GetAgility();
	ContinueAction();
	return !IsActionFinished();
}

void EnemyAIComponent::ResetAction()
{
	// ターン内の進行だけをリセットし、捜索・帰還の記憶は維持する。
	m_ActionState = EnemyActionState::Ready;
	m_RemainingMovePoints = 0;
}

//=====================================================
// Attack
//=====================================================
bool EnemyAIComponent::IsAdjacent(GameObject* target) const
{
    auto* owner = GetOwner();
    const auto* selfGrid =
        owner ? owner->GetComponent<GridPositionComponent>() : nullptr;
    const auto* targetGrid =
        target ? target->GetComponent<GridPositionComponent>() : nullptr;

    if (!selfGrid || !targetGrid)
    {
        return false;
    }

    // 現在はマンハッタン距離。標準値1で上下左右が攻撃範囲。
    const int distance = GridDistance(
        selfGrid->GetGridPosition(), targetGrid->GetGridPosition());
    return distance > 0 && distance <= m_Parameter.AttackRange;
}

bool EnemyAIComponent::TryAttack(
	GameObject* player)
{
	if (!player)
	{
		return false;
	}

	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		return false;
	}

	auto* enemyStatus =
		owner->GetComponent<
		CharacterStatusComponent>();

	auto* playerStatus =
		player->GetComponent<
		CharacterStatusComponent>();

	auto* enemyGrid =
		owner->GetComponent<
		GridPositionComponent>();

	auto* playerGrid =
		player->GetComponent<
		GridPositionComponent>();

	if (!enemyStatus ||
		!playerStatus ||
		!enemyGrid ||
		!playerGrid)
	{
		m_ActionState =
			EnemyActionState::Finished;

		return false;
	}

	if (enemyStatus->IsDead() ||
		playerStatus->IsDead())
	{
		m_ActionState =
			EnemyActionState::Finished;

		return false;
	}

	if (!IsAdjacent(
		player))
	{
		m_ActionState =
			EnemyActionState::Finished;

		return false;
	}

	const GridPosition enemyPosition =
		enemyGrid->GetGridPosition();

	const GridPosition playerPosition =
		playerGrid->GetGridPosition();

	//=================================================
	// Player方向を向く
	//=================================================

	auto* transform =
		owner->GetComponent<
		TransformComponent>();

	if (transform)
	{
		transform->
			FaceGridPosition(
				enemyPosition,
				playerPosition);
	}

	//=================================================
	// Attack Animation
	//=================================================

	auto* characterAnimation =
		owner->GetComponent<
		CharacterAnimationComponent>();

	if (characterAnimation)
	{
		characterAnimation->
			ChangeState(
				CharacterAnimationState::Attack);

		// Animation終了待ちへ。
		m_ActionState =
			EnemyActionState::Attacking;
	}
	else
	{
		// Animationが無い場合は
		// 即座に行動終了扱い。
		m_ActionState =
			EnemyActionState::Finished;
	}

	//=================================================
	// Damage Effect
	//=================================================
	//
	// Damage適用はEffectSystemへ統一する。
	//
	// 現段階ではDamage値として
	// CharacterStatusComponent::GetAttackPower()
	// を使用する。
	//=================================================

	GridMap* gridMap =
		enemyGrid->
		GetGridMap();

	if (!gridMap)
	{
		m_ActionState =
			EnemyActionState::Finished;

		return false;
	}

	EffectDefinition damageEffect;

	damageEffect.Type =
		EffectType::Damage;

	damageEffect.Power =
		enemyStatus->
		GetAttackPower();

	damageEffect.AffectSelf =
		false;

	damageEffect.AffectAllies =
		false;

	damageEffect.AffectEnemies =
		true;

	const bool applied =
		EffectSystem::
		ApplyEffect(
			*gridMap,
			owner,
			player,
			damageEffect);

	if (!applied)
	{
		OutputDebugStringA(
			"[EnemyAI] "
			"Attack Effect failed.\n");

		return false;
	}

	char buffer[128]{};

	sprintf_s(
		buffer,
		"[EnemyAI] "
		"Attack Player Damage=%d\n",
		damageEffect.Power);

	OutputDebugStringA(
		buffer);

	return true;
}

GameObject* EnemyAIComponent::FindVisibleHostile() const
{
	auto* owner = GetOwner();
	const auto* grid = owner ? owner->GetComponent<GridPositionComponent>() : nullptr;
	auto* map = grid ? grid->GetGridMap() : nullptr;
	if (!map)
	{
		return nullptr;
	}

	const auto position = grid->GetGridPosition();
	const auto faction = GetCombatFaction(owner->GetTag());
	GameObject* nearest = nullptr;
	int bestDistance = m_Parameter.VisionRange + 1;

	// マップ全体ではなく、敵自身の視界内の占有マスだけを調べる。
	for (int y = -m_Parameter.VisionRange; y <= m_Parameter.VisionRange; ++y)
	{
		for (int x = -m_Parameter.VisionRange; x <= m_Parameter.VisionRange; ++x)
		{
			const int distance = std::abs(x) + std::abs(y);
			const GridPosition cell{ position.X + x, position.Y + y };

			if (distance >= bestDistance || !map->IsInside(cell) ||
				GridDistance(m_Home, cell) > m_Parameter.ChaseRange)
			{
				continue;
			}

			auto* candidate = map->GetOccupant(cell);
			if (!candidate || candidate == owner || candidate->IsDestroy() ||
				!candidate->IsActive() ||
				!AreCombatHostile(faction, GetCombatFaction(candidate->GetTag())))
			{
				continue;
			}

			const auto* status =
				candidate->GetComponent<CharacterStatusComponent>();
			if (status && !status->IsDead())
			{
				nearest = candidate;
				bestDistance = distance;
			}
		}
	}

	return nearest;
}

bool EnemyAIComponent::TryMoveToward(
	const GridPosition& goal, int stopRange, int leash)
{
	auto* owner = GetOwner();
	const auto* grid = owner ? owner->GetComponent<GridPositionComponent>() : nullptr;
	auto* map = grid ? grid->GetGridMap() : nullptr;
	if (!map || m_RemainingMovePoints <= 0)
	{
		return false;
	}

	const auto current = grid->GetGridPosition();
	std::vector<GridPosition> bestPath;

	// 追跡時は敵対対象の占有マスではなく、攻撃可能な空きマスをゴールにする。
	for (int y = -stopRange; y <= stopRange; ++y)
	{
		for (int x = -stopRange; x <= stopRange; ++x)
		{
			const GridPosition destination{ goal.X + x, goal.Y + y };
			if (GridDistance(destination, goal) > stopRange ||
				!map->IsInside(destination) || !map->CanMoveTo(destination))
			{
				continue;
			}

			const auto path = GridPathFinder::FindPath(*map, current, destination);
			if (path.size() <= 1 ||
				(!bestPath.empty() && path.size() >= bestPath.size()))
			{
				continue;
			}

			// 追跡・捜索では経路全体を縄張り中心からの限界内に収める。
			if (leash >= 0 && std::any_of(path.begin(), path.end(),
				[this, leash](const GridPosition& cell)
				{
					return GridDistance(m_Home, cell) > leash;
				}))
			{
				continue;
			}

			bestPath = path;
		}
	}

	return bestPath.size() > 1 && BeginMove(bestPath[1]);
}

bool EnemyAIComponent::TryPatrolStep()
{
	auto* owner = GetOwner();
	const auto* grid = owner ? owner->GetComponent<GridPositionComponent>() : nullptr;
	auto* map = grid ? grid->GetGridMap() : nullptr;
	if (!map || m_RemainingMovePoints <= 0)
	{
		return false;
	}

	constexpr GridPosition directions[] = {
		{1, 0}, {0, 1}, {-1, 0}, {0, -1}
	};
	const auto current = grid->GetGridPosition();

	// 現在の方向を優先し、壁や縄張りの端では別方向を試す。
	for (int i = 0; i < 4; ++i)
	{
		const int index = (m_PatrolDirection + i) % 4;
		const auto direction = directions[index];
		const GridPosition next{ current.X + direction.X, current.Y + direction.Y };

		if (GridDistance(m_Home, next) <= m_Parameter.TerritoryRange &&
			map->IsInside(next) && map->CanMoveTo(next) && BeginMove(next))
		{
			m_PatrolDirection = index;
			return true;
		}
	}

	return false;
}

void EnemyAIComponent::ContinueAction()
{
	auto* owner = GetOwner();
	const auto* grid = owner ? owner->GetComponent<GridPositionComponent>() : nullptr;
	if (!grid)
	{
		FinishTurn();
		return;
	}

	const GridPosition current = grid->GetGridPosition();
	if (current == m_Home)
	{
		m_Returning = false;
	}
	else if (GridDistance(m_Home, current) > m_Parameter.ChaseRange)
	{
		m_Returning = true;
		m_HasLastKnownTarget = false;
	}

	if (!m_Returning)
	{
		// ターン開始時と1マス到着時に再索敵する。
		if (auto* target = FindVisibleHostile())
		{
			const auto* targetGrid = target->GetComponent<GridPositionComponent>();
			if (targetGrid)
			{
				m_LastKnownTarget = targetGrid->GetGridPosition();
				m_HasLastKnownTarget = true;

				if (IsAdjacent(target))
				{
					m_Behavior = EnemyAIState::Attack;
					if (!TryAttack(target) && !IsAttacking())
					{
						FinishTurn();
					}
					return;
				}

				m_Behavior = EnemyAIState::Chase;
				if (m_RemainingMovePoints <= 0)
				{
					FinishTurn();
					return;
				}

				if (TryMoveToward(m_LastKnownTarget,
					m_Parameter.AttackRange, m_Parameter.ChaseRange))
				{
					return;
				}

				// 見えているが経路がない。このターンは帰還へ進む。
				m_HasLastKnownTarget = false;
				m_Returning = true;
			}
		}
	}

	if (!m_Returning && m_HasLastKnownTarget)
	{
		m_Behavior = EnemyAIState::Search;
		if (current != m_LastKnownTarget)
		{
			if (m_RemainingMovePoints <= 0)
			{
				FinishTurn();
				return;
			}

			if (TryMoveToward(m_LastKnownTarget, 0, m_Parameter.ChaseRange))
			{
				return;
			}
		}

		// 最後に見た地点で見つからない、またはそこまで進めない。
		m_HasLastKnownTarget = false;
		m_Returning = true;
	}

	if (m_Returning || GridDistance(m_Home, current) > m_Parameter.TerritoryRange)
	{
		if (!(current == m_Home))
		{
			m_Behavior = EnemyAIState::Return;
			m_Returning = true;
			if (TryMoveToward(m_Home, 0, -1))
			{
				return;
			}

			FinishTurn();
			return;
		}

		m_Returning = false;
	}

	if (m_Behavior == EnemyAIState::Patrol &&
		m_ActionState == EnemyActionState::Moving)
	{
		// 巡回は1歩で終了。次の敵ターンでは一度待機する。
		m_WaitBeforePatrol = true;
		FinishTurn();
		return;
	}

	if (m_WaitBeforePatrol)
	{
		m_Behavior = EnemyAIState::Idle;
		m_WaitBeforePatrol = false;
		FinishTurn();
		return;
	}

	m_Behavior = EnemyAIState::Patrol;
	if (!TryPatrolStep())
	{
		FinishTurn();
	}
}

void EnemyAIComponent::FinishTurn()
{
	m_ActionState = EnemyActionState::Finished;

	if (auto* owner = GetOwner())
	{
		if (auto* animation = owner->GetComponent<CharacterAnimationComponent>())
		{
			animation->ReturnToIdle();
		}
	}
}

//=====================================================
// Movement
//=====================================================
bool EnemyAIComponent::BeginMove(
	const GridPosition& nextPosition)
{
	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		return false;
	}

	auto* gridPosition =
		owner->GetComponent<
		GridPositionComponent>();

	auto* transform =
		owner->GetComponent<
		TransformComponent>();

	if (!gridPosition ||
		!transform)
	{
		return false;
	}

	const GridPosition currentPosition =
		gridPosition->GetGridPosition();

	//=================================================
	// 移動方向を向く
	//=================================================

	transform->
		FaceGridPosition(
			currentPosition,
			nextPosition);

	//=================================================
	// Move Animation開始
	//=================================================

	auto* animation =
		owner->GetComponent<
		CharacterAnimationComponent>();

	if (animation)
	{
		// 人型は追跡だけRun。モデル別のクリップは生成時の設定を使う。
		animation->ChangeState(m_Behavior == EnemyAIState::Chase
			? CharacterAnimationState::Chase
			: CharacterAnimationState::Move);
	}

	m_NextGridPosition =
		nextPosition;

	m_ActionState =
		EnemyActionState::Moving;

	return true;
}

void EnemyAIComponent::UpdateMovement(
	uint64_t delta)
{
	GameObject* owner =
		GetOwner();

	if (!owner)
	{
		m_ActionState =
			EnemyActionState::Finished;

		return;
	}

	auto* gridPosition =
		owner->GetComponent<
		GridPositionComponent>();

	auto* transform =
		owner->GetComponent<
		TransformComponent>();

	if (!gridPosition ||
		!transform)
	{
		m_ActionState =
			EnemyActionState::Finished;

		return;
	}

	GridMap* gridMap =
		gridPosition->GetGridMap();

	if (!gridMap)
	{
		m_ActionState =
			EnemyActionState::Finished;

		return;
	}

	//=================================================
	// 移動先World座標
	//=================================================

	const Vector3 targetPosition =
		gridMap->GridToWorld(
			m_NextGridPosition);

	Vector3 currentPosition =
		transform->GetPosition();

	Vector3 direction =
		targetPosition -
		currentPosition;

	const float distance =
		direction.Length();

	constexpr float ARRIVE_EPSILON =
		0.01f;

	//=================================================
	// 到着
	//=================================================

	if (distance <=
		ARRIVE_EPSILON)
	{
		transform->SetPosition(
			targetPosition);

		// 論理Grid位置を更新。
		if (!gridPosition->
			SetGridPosition(
				m_NextGridPosition))
		{
			m_ActionState =
				EnemyActionState::Finished;

			return;
		}

		--m_RemainingMovePoints;

		// 次の行動を判断。
		ContinueAction();

		return;
	}

	//=================================================
	// Transform補間
	//=================================================

	direction.Normalize();

	// deltaがミリ秒の場合。
	const float deltaSeconds =
		static_cast<float>(delta) / 1000.0f;

	const float moveDistance =
		m_MoveSpeed *
		deltaSeconds;

	if (moveDistance >=
		distance)
	{
		transform->SetPosition(
			targetPosition);
	}
	else
	{
		// 他のEntityが進入先を塞いだ場合は、確定済みマスへ戻す。
		transform->SetPosition(gridMap->GridToWorld(gridPosition->GetGridPosition()));
		FinishTurn();
		return;
	}
}

//=====================================================
// Debug UI
//=====================================================
void EnemyAIComponent::DrawDebugUI()
{
	// 個体別パラメータと、捜索に使っている座標を確認する。
	ImGui::Text("Behavior: %d", static_cast<int>(m_Behavior));
	ImGui::Text("Turn action: %d", static_cast<int>(m_ActionState));
	ImGui::Text("Home: (%d, %d)", m_Home.X, m_Home.Y);
	ImGui::Text("Vision / Territory / Chase: %d / %d / %d",
		m_Parameter.VisionRange, m_Parameter.TerritoryRange, m_Parameter.ChaseRange);
	ImGui::Text("Move points left: %d", m_RemainingMovePoints);
	if (m_HasLastKnownTarget)
	{
		ImGui::Text("Last seen: (%d, %d)",
			m_LastKnownTarget.X, m_LastKnownTarget.Y);
	}
}