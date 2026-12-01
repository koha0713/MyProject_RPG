#include "TurnManager.h"

//=====================================================
// ライフサイクル
//=====================================================

void TurnManager::Initialize()
{
	// ゲーム開始時はPlayerPhase
	m_Phase =
		TurnPhase::Player;

	// 初回Turnは0から開始する。
	m_TurnCount = 0;
}

void TurnManager::Update()
{
	//=================================================
	// 現段階では処理なし
	//=================================================
	//
	// TurnManager自身は
	// Phaseを自動的に進行させない。
	//
	// Player / Enemyの行動終了条件は
	// FieldScene側が判断する。
	//
	// その結果、
	//
	// EndPlayerTurn()
	//
	// または
	//
	// EndEnemyTurn()
	//
	// が呼ばれる。
	//=================================================
}

//=====================================================
// ターン終了処理
//=====================================================

void TurnManager::EndPlayerTurn()
{
	// Player Phase以外では
	// PlayerTurn終了処理を行わない。
	if (m_Phase !=
		TurnPhase::Player)
	{
		return;
	}

	//====================
	// Player -> Enemy
	//====================

	m_Phase =
		TurnPhase::Enemy;
}

void TurnManager::EndEnemyTurn()
{
	// Enemy Phase以外では
	// EnemyTurn終了処理を行わない。
	if (m_Phase !=
		TurnPhase::Enemy)
	{
		return;
	}

	// 現時点ではEnemyPhase終了時にTurnCountを1増加する。
	// NPC Phaseが追加される場合はNPCPhase終了時に増加するように変更すること！
	++m_TurnCount;

	// Player Phaseへ戻す。
	m_Phase =
		TurnPhase::Player;
}