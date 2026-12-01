#include "Enemy.h"
#include "Player.h"
#include "GameConfig.h"
#include "SoundManager.h"
#include "Random.h"
#include "MagicEffectManager.h"

Enemy::Enemy(Random& random)
	: random(random)
{
	// 初期化
	isActive = true;
	hasTargetPosition = false;

	// 無敵時間関係
	isInvincible = false;
	invincibleTimer = 0.0f;
}

Enemy::~Enemy() {

	// リソースの開放
	MV1DeleteModel(modelHandle);
}

void Enemy::SwitchAnimation(int animationNum) {

	// 同じアニメーションの場合処理しない
	if (currentAnim == animationNum) return;

	MV1DetachAnim(modelHandle, attachIndex);

	// animTableを使い、子クラスごとの異なるアニメーション番号を取得する
	attachIndex = MV1AttachAnim(modelHandle, animTable[animationNum].animIndex);

	totalTime = MV1GetAttachAnimTotalTime(modelHandle, attachIndex);
	animTime = 0.0f;
	currentAnim = animationNum;
}

void Enemy::Update(Player& player, float deltaTime) {

	// アニメーション再生タイマーを進める
	UpdateAnim();

	// アニメーションの再生時間を反映
	MV1SetAttachAnimTime(modelHandle, attachIndex, animTime);

	// 無敵時間計測
	if (isInvincible)
	{
		invincibleTimer += deltaTime;

		if (invincibleTimer >= invincibleTime)
		{
			invincibleTimer = 0.0f;
			isInvincible = false;
		}
	}
}

void Enemy::UpdatePatrol(const Player& player) {

	if (!hasTargetPosition)
	{
		// 目的地X,Z座標の範囲設定
		targetX = random.GetRandomFloat(GameConfig::FIELD_MIN_X, GameConfig::FIELD_MAX_X);
		targetZ = random.GetRandomFloat(GameConfig::FIELD_MIN_Z, GameConfig::FIELD_MAX_Z);

		// 目的地到着まで再計算しない
		hasTargetPosition = true;
	}

	// 到着判定に使うため、移動前の目的地までの距離を受け取る
	float distance = MoveToward(targetX, targetZ, speed);

	if (distance <= 5.0f)
	{
		// 目的地を再計算
		hasTargetPosition = false;
	}

	// プレイヤーが追跡範囲内に入ったか
	if (IsPlayerInChaseRange(player))
	{
		state = ENEMY_CHASE;
		SwitchAnimation(ENEMY_ANIM_DASH);
	}

	MV1SetPosition(modelHandle, VGet(x, y, z));
}

void Enemy::UpdateChase(const Player& player) {

	// プレイヤーが追跡範囲外に出たか
	if (!IsPlayerInChaseRange(player))
	{
		state = ENEMY_PATROL;
		SwitchAnimation(ENEMY_ANIM_WALK);
	}

	// プレイヤーが攻撃範囲内に入ったか
	if (IsPlayerInAttackRange(player))
	{
		state = ENEMY_ATTACK;
		SwitchAnimation(ENEMY_ANIM_ATTACK);
	}

	MoveToward(player.GetPosition().x, player.GetPosition().z, dashSpeed);

	MV1SetPosition(modelHandle, VGet(x, y, z));
}

void Enemy::UpdateAttack(const Player& player, float deltaTime) {

	// 攻撃判定を無効
	hitBox.isAttackActive = false;

	// 攻撃中
	if (currentAnim == ENEMY_ANIM_ATTACK)
	{
		// アニメーション再生時間の割合で攻撃判定を拡大縮小する
		float t = animTime / totalTime;

		// サイン波に変換
		float wave = sinf(t * DX_PI_F);

		// 最大でOFFSET分伸びる
		float stepOffset = wave * ATTACK_STEP_OFFSET;

		// プレイヤーの方向に向ける
		float dx = player.GetPosition().x - x;
		float dz = player.GetPosition().z - z;
		angleY = atan2f(dx, dz) + DX_PI_F;
		MV1SetRotationXYZ(modelHandle, VGet(0, angleY, 0));

		// アニメーション再生時間の割合 0.3〜0.7 の間のみ当たり判定を発生
		bool isAttackHitActive = (t >= ATTACK_HIT_START_RATIO && t <= ATTACK_HIT_END_RATIO);


		// 構造体に代入
		hitBox.isAttackActive = isAttackHitActive;
		hitBox.x = x - sinf(angleY) * stepOffset;
		hitBox.z = z - cosf(angleY) * stepOffset;
		hitBox.radius = attackRadius;

		// 攻撃終了したらクール開始
		if (animTime >= totalTime)
		{
			// 攻撃判定を無効
			hitBox.isAttackActive = false;

			SwitchAnimation(ENEMY_ANIM_ATTACKCOOL);
		}
	}
	else if (currentAnim == ENEMY_ANIM_ATTACKCOOL)
	{
		float dx = player.GetPosition().x - x;
		float dz = player.GetPosition().z - z;

		angleY = atan2f(dx, dz) + DX_PI_F;
		MV1SetRotationXYZ(modelHandle, VGet(0, angleY, 0));
		isAttackCoolTimer += deltaTime;

		if (isAttackCoolTimer >= attackCoolTime)
		{
			isAttackCoolTimer = 0.0f;

			// プレイヤーが攻撃範囲内にいる場合
			if (IsPlayerInAttackRange(player))
			{
				SwitchAnimation(ENEMY_ANIM_ATTACK);
				state = ENEMY_ATTACK;
				animTime = 0.0f;
			}
			else // 攻撃範囲外にいる場合
			{
				SwitchAnimation(ENEMY_ANIM_DASH);
				state = ENEMY_CHASE;
			}
		}
	}
}

float Enemy::MoveToward(float targetX, float targetZ, float speed) {

	float dx = targetX - x;
	float dz = targetZ - z;

	float distance = sqrt(dx * dx + dz * dz);

	if (distance > 0.0f)
	{
		float dirX = dx / distance;
		float dirZ = dz / distance;

		angleY = atan2f(dx, dz) + DX_PI_F;
		MV1SetRotationXYZ(modelHandle, VGet(0, angleY, 0));

		x += dirX * speed;
		z += dirZ * speed;
	}

	return distance;
}

void Enemy::UpdateAnim() {

	// アニメーションごとに設定した時間分進める
	animTime += animTable[currentAnim].animSpeed;

	// 総再生時間を超えたらループ
	if (animTime >= totalTime)
	{
		// アニメーションをループさせるか
		if (animTable[currentAnim].loop)
		{
			// 再生時間をリセットしてループ
			animTime = 0.0f;
		}
		else
		{
			// 再生を停止
			animTime = totalTime;
		}
	}
}

// 被弾できる状態かどうか返す
bool Enemy::CanBeHit() const {

	if (hp <= 0) return false;              // 死亡
	if (isInvincible) return false;         // 無敵状態
	if (state == ENEMY_SPAWN) return false; // スポーン中

	return true; // ヒットできる状態
}

// ダメージを与え、死亡した場合はtrueを返す
bool Enemy::TakeDamage(int value, const SoundManager& soundManager) {
	
	// 無敵時間中は処理しない
	if (isInvincible) return false;

	// スポーン中は処理しない
	if (state == ENEMY_SPAWN) return false;

	// 効果音再生を依頼(引数でタイプを渡す)
	soundManager.PlaySe(SoundType::AttackHit);

	SwitchAnimation(ENEMY_ANIM_DAMAGE);

	// 無敵時間開始
	isInvincible = true;

	state = ENEMY_DAMAGE;

	hp -= value;
	
	// 死亡した場合
	if (hp <= 0)
	{
		Die();

		// 死亡したことを伝える
		return true;
	}

	return false;
}

void Enemy::Die() {

	deathTimer = 0.0f;
	hp = 0;
	SwitchAnimation(ENEMY_ANIM_DEATH);
	state = ENEMY_DEATH;
}

void Enemy::Draw() const {

	if (!isActive) return;

	DrawModel();

	// 生存中かつスポーン演出後のみ影を描画する
	if (hp > 0 && state != ENEMY_SPAWN)
	{
		// 影を描画
		DrawSphere3D(VGet(x, y - 5.5f, z), 8.0f, 10, GetColor(0, 0, 0), GetColor(0, 0, 0), TRUE);
	}
}

void Enemy::DrawUI() const {

	if (!isActive) return;

	// HPが最大値の場合は描画しない
	if (hp >= maxHp) return;

	VECTOR pos = VGet(x, y, z);
	pos.y += ENEMY_HPGAUGE_WORLD_OFFSET_Y;

	// ワールド座標をスクリーン座標に変換
	VECTOR screenPos = ConvWorldPosToScreenPos(pos);

	// 現在HPの割合(0.0～1.0)
	const float hpRate = static_cast<float>(hp) / maxHp;

	int color = GetColor(0, 255, 0);

	// HPが半分以下でゲージを黄色にする
	if (hpRate <= HP_GAUGE_YELLOW_VALUE)
	{
		color = GetColor(255, 255, 0);
	}

	int gaugeLeft = screenPos.x + ENEMY_HPGAUGE_OFFSET_X;
	int gaugeTop = screenPos.y + ENEMY_HPGAUGE_OFFSET_Y;
	int gaugeRight  = screenPos.x + ENEMY_HPGAUGE_OFFSET_X + hpGaugeWidth;
	int gaugeBottom = screenPos.y;

	// HPゲージ
	// 背景(赤)
	DrawBox(gaugeLeft, gaugeTop, gaugeRight, gaugeBottom, GetColor(255, 0, 0), TRUE);

	// 現在HP(緑)
	DrawBox(gaugeLeft, gaugeTop, gaugeLeft + int(hpGaugeWidth * hpRate), gaugeBottom, color, TRUE);

	// 枠線(白)
	DrawLineBox(gaugeLeft, gaugeTop, gaugeRight, gaugeBottom, GetColor(255, 255, 255));
}

VECTOR Enemy::GetBodyPosition() const {

	// 指定したボーンの番号を取得
	int frame = MV1SearchFrame(modelHandle, BODY_BONE_NAME);
	// ボーンが無いモデルは論理座標
	if (frame < 0)
	{
		return GetPosition();
	}
	// アニメーションを反映した実際の座標
	return MV1GetFramePosition(modelHandle, frame);
}

bool Enemy::IsPlayerInChaseRange(const Player& player) const {

	// 自分とプレイヤーの距離が±chaseRangeRadius未満の場合CHASE状態へ
	float dx = player.GetPosition().x - x;
	float dz = player.GetPosition().z - z;

	return (dx * dx + dz * dz) < (chaseRangeRadius * chaseRangeRadius);
}

bool Enemy::IsPlayerInAttackRange(const Player& player) const {

	// // 自分とプレイヤーの距離が±attackRangeRadius未満の場合CHASE状態へ[
	float dx = player.GetPosition().x - x;
	float dz = player.GetPosition().z - z;

	return (dx * dx + dz * dz) < (attackRangeRadius * attackRangeRadius);
}
