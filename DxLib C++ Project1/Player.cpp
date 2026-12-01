#include "Player.h"
#include "Sword.h"
#include "Ground.h"
#include "GameConfig.h"
#include "FontManager.h"
#include "SoundManager.h"
#include "PlayerDataLoader.h"
#include "Random.h"
#include "InputManager.h"
#include "Logger.h"
#include "SpriteManager.h"
#include "DxLib.h"
#include <cmath>
#include <algorithm>

const PlayerAnimData PLAYER_ANIM_TABLE[] = {

// アニメーション番号, アニメーション再生スピード, ループ設定

	{12, 0.15f, false},
	{13, 0.2f, false},
	{9, 0.1f, true},
	{15, 0.3f, true},
	{11, 0.4f, true},
	{7,  0.3f, false},
	{2,  0.3f, false},
	{5,  0.3f, false},
	{6,  0.3f, false},
};

Player::Player(Random& random, const InputManager& inputManager, const SpriteManager& spriteManager)
	: random(random), inputManager(inputManager), groundEffect(random), spriteManager(spriteManager)
{

	if (!PlayerDataLoader::Load((playerDataTable)))
	{
		WriteLog(LogLevel::Error, "プレイヤーデータの読み込みに失敗しました");
	}

	// プレイヤーモデルを読み込む
	modelHandle = MV1LoadModel(playerDataTable.modelPath.c_str());

	//テクスチャ反映
	playerTexHandle = LoadGraph(playerDataTable.texturePath.c_str());
	MV1SetTextureGraphHandle(modelHandle, 0, playerTexHandle, FALSE);

	// モデルを拡大
	scale = playerDataTable.scale;
	MV1SetScale(modelHandle, VGet(scale, scale, scale));

	// 初期座標にセット
	MV1SetPosition(modelHandle, VGet(x, y, z));

	// 初期値設定
	Reset();
	
	sword.SetUpBone(modelHandle);
}

void Player::Reset() {

	// フィールド中央にスポーン
	x = 0.0f;
	y = 0.0f;
	z = 0.0f;
	angleY = 0.0f;

	// JSONファイルから読み込んだデータを代入
	hp = playerDataTable.maxHp;

	maxHp = playerDataTable.maxHp;

	attackPower = playerDataTable.attackPower;

	speed = playerDataTable.speed;

	dashMultiplier = playerDataTable.dashMultiplier;

	level = playerDataTable.startLevel;

	nextLevelExp = playerDataTable.startNextLevelExp;

	attackRadius = playerDataTable.attackRadius;

	bodyRadius = playerDataTable.bodyRadius;

	levelUpAttackPower = playerDataTable.levelUpAttackPower;

	nextLevelExpMultiplier = playerDataTable.nextLevelExpMultiplier;

	invincibleTime = playerDataTable.invincibleTime;

	hideTime = playerDataTable.hideTime;

	exp = 0;

	invincibleTimer = 0.0f;
	deathTimer = 0.0f;

	isActive = true;
	isDead = false;

	// 最初はスポーン状態
	state = PlayerState::Spawn;

	int anim = random.GetRandomInt(0, 1);

	// 2種類のアニメーションからランダムに選ぶ
	if (anim == 0)
	{
		AnimSwitch(PlayerAnimation::SpawnAir);
	}
	else
	{
		AnimSwitch(PlayerAnimation::SpawnGround);
	}
}

void Player::Update(float deltaTime, const Ground& ground) {

	// 死亡した場合処理しない
	if (!isActive) return;

	groundEffect.Update(deltaTime);

	switch (state)
	{
	case PlayerState::Spawn:

		UpdateSpawn();

		break;

	case PlayerState::Idle:

		UpdateIdle();

		break;

	case PlayerState::Walk:

		UpdateWalk(ground);

		break;

	case PlayerState::Dash:

		UpdateDash(ground);

		break;

	case PlayerState::Attack:

		UpdateAttack();

		break;

	case  PlayerState::Damage:

		UpdateDamage();

		break;

	case  PlayerState::Death:

		UpdateDeath(deltaTime);

		break;
	}

	// 無敵時間計測
	if (isInvincible)
	{
		invincibleTimer += deltaTime;

		// 無敵時間終了時にタイマーをリセット
		if (invincibleTimer >= invincibleTime)
		{
			isInvincible = false;
			invincibleTimer = 0.0f;
		}
	}

	// 再生時間を進める
	animTime += PLAYER_ANIM_TABLE[currentAnim].animSpeed;

	// アニメーション総再生時間を超えた場合
	if (animTime >= totalTime)
	{
		// ループ設定がTrueの場合
		if (PLAYER_ANIM_TABLE[currentAnim].loop)
		{
			// タイマーリセットしてループ
			animTime = 0.0f;
		}
		else
		{
			// 再生を停止
			animTime = totalTime;
		}
	}

	// アクティブ時のみ処理
	if (levelUpEffect.IsActive())
	{
		// エフェクトの追尾/更新
		levelUpEffect.SetPosition(GetHeadEffectPosition());
		levelUpEffect.Update(deltaTime);
	}

	if (recoveryEffect.IsActive())
	{
		recoveryEffect.SetPosition(GetHeadEffectPosition());
		recoveryEffect.Update(deltaTime);
	}

	if (expEffect.IsActive())
	{
		expEffect.SetPosition(GetBodyEffectPosition());
		expEffect.Update(deltaTime);
	}



	// 移動範囲を制限
	ClampPosition();

	// 時刻をセット
	MV1SetAttachAnimTime(modelHandle, attachIndex, animTime);

	// キャラの移動
	MV1SetPosition(modelHandle, VGet(x, y, z));

	// 向きのセット
	MV1SetRotationXYZ(modelHandle, VGet(0.0f, angleY, 0.0f));

	// 武器を手のボーンに追従
	sword.Update(modelHandle);
}

// 被弾できる状態かどうか返す
bool Player::CanBeHit() const {

	if (hp <= 0) return false;                     // 死亡
	if (isInvincible) return false;                // 無敵状態
	if (state == PlayerState::Spawn) return false; // スポーン中

	return true; // ヒットできる状態
}

void Player::TakeDamage(int value, const SoundManager& soundManager) {

	// 攻撃判定を無効
	attackHitBox.isAttackActive = false;

	// 無敵中なら処理しない
	if (isInvincible) return;

	// 死亡しているなら処理しない
	if (isDead) return;

	// 効果音再生を依頼(引数でタイプを渡す)
	soundManager.PlaySe(SoundType::AttackHit);

	// 被弾アニメーション設定
	AnimSwitch(PlayerAnimation::Damage);

	// 無敵時間開始
	isInvincible = true;

	state = PlayerState::Damage;

	hp -= value;

	// HPの値を制限
	hp = std::clamp(hp, 0, maxHp);

	// 死亡判定
	if (hp <= 0)
	{
		Die();
	}
}

void Player::Recovery(int value) {

	recoveryEffect.Play(GetHeadEffectPosition(), spriteManager.GetClip(EffectType::Recovery));

	hp += value;

	// HPを範囲内の値にする(0～maxHp)
	hp = std::clamp(hp, 0, maxHp);
}

void Player::AddExp(int value, const SoundManager& soundManager) {

	expEffect.Play(GetBodyEffectPosition(), spriteManager.GetClip(EffectType::Exp));

	exp += value;

	// 保持している経験値量がレベルアップに必要な量を上回っている間ループさせる
	while (exp >= nextLevelExp)
	{
		// 余った経験値を次のレベルに引き継ぐ
		exp -= nextLevelExp;
		LevelUp(soundManager);
	}
}

void Player::LevelUp(const SoundManager& soundManager) {

	// 効果音再生を依頼(引数でタイプを渡す)
	soundManager.PlaySe(SoundType::LevelUp);

	level += 1;

	// レベルが上がるたびに攻撃力上昇
	attackPower += levelUpAttackPower;

	// 次のレベルアップにかかる経験値量を1.3倍にする
	nextLevelExp = static_cast<int>(nextLevelExp * nextLevelExpMultiplier);
	levelUpEffect.Play(GetHeadEffectPosition(), spriteManager.GetClip(EffectType::LevelUp));
}

void Player::Draw() const {

	if (!isActive) return;

	// モデルを描画
	MV1DrawModel(modelHandle);

	// 生存中かつスポーン演出後のみ影を描画する
	if (hp > 0 && state != PlayerState::Spawn)
	{
		// 影を描画
		DrawSphere3D(VGet(x, y - 5.5f, z), 8.0f, 10, GetColor(0, 0, 0), GetColor(0, 0, 0), TRUE);
	}

	sword.Draw();

	groundEffect.Draw();
}

void Player::DrawUI(const FontManager& fontManager) const {

	deathEffect.Draw();
	if (!isActive) return;

	DrawHpGauge(fontManager);

	DrawExpGauge(fontManager);

	if (levelUpEffect.IsActive())
	{
		levelUpEffect.Draw();
	}

	if (recoveryEffect.IsActive())
	{
		recoveryEffect.Draw();
	}

	if (expEffect.IsActive())
	{
		expEffect.Draw();
	}

}

// スポーン状態
void Player::UpdateSpawn() {

	// スポーン完了後は待機状態へ遷移
	if (animTime >= totalTime)
	{
		state = PlayerState::Idle;
	}
}

// 待機状態
void Player::UpdateIdle() {

	// 入力が無い場合待機アニメーション再生
	AnimSwitch(PlayerAnimation::Idle);

	// 攻撃が最優先
	// 攻撃入力があれば攻撃状態へ
	if (IsAttackInput())
	{
		state = PlayerState::Attack;
	}
	else if (IsMoveInput()) // 移動入力があった場合
	{
		// 移動入力中かつダッシュ入力中ならダッシュ状態へ
		if (IsDashInput())
		{
			state = PlayerState::Dash;
		}
		else
		{
			state = PlayerState::Walk;
		}
	}
}

void Player::UpdateWalk(const Ground& ground) {

	AnimSwitch(PlayerAnimation::Walk);

	SpawnGroundEffect(ground);

	// 現在のマスのタイプごとに移動速度を変化させる
	Move(speed * ground.GetSpeedMultiplierAtWorldPos(x, z));

	// 移動入力がなくなった場合
	if (!IsMoveInput())
	{
		state = PlayerState::Idle;
	}

	// ダッシュ入力があった場合
	if (IsDashInput())
	{
		state = PlayerState::Dash;
	}

	// 攻撃入力があった場合
	if (IsAttackInput())
	{
		state = PlayerState::Attack;
	}
}

void Player::UpdateDash(const Ground& ground) {

	AnimSwitch(PlayerAnimation::Dash);

	SpawnGroundEffect(ground);

	// 現在のマスのタイプごとに移動速度を変化させる
	Move(speed * dashMultiplier * ground.GetSpeedMultiplierAtWorldPos(x, z));

	if (!IsMoveInput())
	{
		state = PlayerState::Idle;
	}

	if (!IsDashInput())
	{
		state = PlayerState::Walk;
	}

	if (IsAttackInput())
	{
		state = PlayerState::Attack;
	}
}

void Player::UpdateAttack() {

	// 攻撃判定を無効
	attackHitBox.isAttackActive = false;

	AnimSwitch(PlayerAnimation::Attack);

	if (currentAnim == static_cast<int>(PlayerAnimation::Attack))
	{
		// 当たり判定が発生するのは10fから18fまで
		bool isAttackHitActive = (animTime >= ATTACK_HIT_START_FRAME && animTime <= ATTACK_HIT_END_FRAME);
		
		// 構造体変数に代入
		attackHitBox.x = sword.GetPosition().x;
		attackHitBox.z = sword.GetPosition().z;
		attackHitBox.radius = attackRadius;
		attackHitBox.isAttackActive = isAttackHitActive;
	}

	// 攻撃アニメーション終了後は待機状態へ遷移
	if (animTime >= totalTime)
	{
		// 攻撃判定を無効
		attackHitBox.isAttackActive = false;
		state = PlayerState::Idle;
	}
}

void Player::UpdateDamage() {

	// 攻撃判定を無効
	attackHitBox.isAttackActive = false;

	AnimSwitch(PlayerAnimation::Damage);

	// ダメージアニメーション終了後は待機状態へ遷移
	if (animTime >= totalTime)
	{
		state = PlayerState::Idle;
	}
}

void Player::UpdateDeath(float deltaTime) {

	deathEffect.Update(deltaTime);

	// 攻撃判定を無効
	attackHitBox.isAttackActive = false;

	if (animTime >= totalTime)
	{
		AnimSwitch(PlayerAnimation::DeathPose);
	}

	deathTimer += deltaTime;

	if (deathTimer >= hideTime)
	{
		// プレイヤーを無効化
		deathTimer = 0.0f;
		isActive = false;
	}
}

void Player::Move(float moveSpeed) {

	float moveX = 0.0f;
	float moveZ = 0.0f;

	// キー入力
	if (inputManager.IsDown(KEY_INPUT_W)) moveZ += 1.0f;
	if (inputManager.IsDown(KEY_INPUT_S)) moveZ -= 1.0f;
	if (inputManager.IsDown(KEY_INPUT_A)) moveX -= 1.0f;
	if (inputManager.IsDown(KEY_INPUT_D)) moveX += 1.0f;

	float length = sqrtf(moveX * moveX + moveZ * moveZ);

	// 0除算対策
	if (length > 0.0f)
	{
		// 正規化
		moveX /= length;
		moveZ /= length;

		x += moveX * moveSpeed;
		z += moveZ * moveSpeed;

		// 移動方向に向ける
		float angle = atan2f(moveX, moveZ) + DX_PI_F;

		angleY = angle;
	}
}

// 歩いているマスタイプに応じてエフェクトを生成
void Player::SpawnGroundEffect(const Ground& ground) {

	// 生成するエフェクトの色を取得
	unsigned int color = ground.GetGroundEffectColor(x, z);

	// 通常マス(0)は出さず、特殊マスのみ生成
	if (color != 0) groundEffect.Spawn(x, z, color);
}

void Player::ClampPosition() {

	// 移動範囲の制限
	if (x < Ground::GetMinXPos()) x = Ground::GetMinXPos();
	if (x > Ground::GetMaxXPos())  x = Ground::GetMaxXPos();
	if (z < Ground::GetMinZPos()) z = Ground::GetMinZPos();
	if (z > Ground::GetMaxZPos())  z = Ground::GetMaxZPos();
}

bool Player::IsMoveInput() {

	return inputManager.IsDown(KEY_INPUT_W) ||
		   inputManager.IsDown(KEY_INPUT_S) ||
		   inputManager.IsDown(KEY_INPUT_A) ||
		   inputManager.IsDown(KEY_INPUT_D);
}

bool Player::IsDashInput() {

	return inputManager.IsDown(KEY_INPUT_LSHIFT) ||
		   inputManager.IsDown(KEY_INPUT_RSHIFT);
}

bool Player::IsAttackInput() {

	return inputManager.IsPressed(KEY_INPUT_SPACE);
}

void Player::DrawHpGauge(const FontManager& fontManager) const {

	// 現在HPの割合(0.0～1.0)
	const float hpRate = static_cast<float>(hp) / maxHp;
	int color = GetColor(0, 255, 0);

	// HPが半分以下でゲージを黄色にする
	if (hpRate <= HP_GAUGE_YELLOW_VALUE)
	{
		color = GetColor(255, 255, 0);
	}

	int gaugeLeft = PLAYER_HPGAUGE_X;
	int gaugeTop = PLAYER_HPGAUGE_Y;
	int gaugeRight = PLAYER_HPGAUGE_X + HP_GAUGE_WIDTH;
	int gaugeBottom = PLAYER_HPGAUGE_Y + PLAYER_HPGAUGE_BOTTOM;

	// HPゲージ
	// HPゲージ背景(赤表示)
	DrawBox(gaugeLeft, gaugeTop, gaugeRight, gaugeBottom, GetColor(255, 0, 0), TRUE);

	// 現在HP(緑表示・ダメージを受けると背景の赤が見えるようになる)
	DrawBox(gaugeLeft, gaugeTop, gaugeLeft + static_cast<int>(HP_GAUGE_WIDTH * hpRate), gaugeBottom, color, TRUE);

	// HPゲージの枠(白表示)
	DrawLineBox(gaugeLeft, gaugeTop, gaugeRight, gaugeBottom, GetColor(255, 255, 255));

	// HPテキストの表示
	DrawFormatStringToHandle(40, gaugeTop, GetColor(255, 0, 0), fontManager.GetPlayerUIFont(), "HP");
}

void Player::DrawExpGauge(const FontManager& fontManager) const {

	// 経験値ゲージ
	const float expRate = static_cast<float>(exp) / nextLevelExp;
	int expGaugeLeft = PLAYER_HPGAUGE_X;

	// HPゲージの下に配置
	int expGaugeTop = PLAYER_HPGAUGE_Y + EXP_GAUGE_OFFSET_Y;
	int expGaugeRight = PLAYER_HPGAUGE_X + HP_GAUGE_WIDTH;
	int expGaugeBottom = expGaugeTop + PLAYER_HPGAUGE_BOTTOM;

	// 背景(黒)
	DrawBox(expGaugeLeft, expGaugeTop, expGaugeRight, expGaugeBottom, GetColor(0, 0, 0), TRUE);
	// 現在経験値(青)
	DrawBox(expGaugeLeft, expGaugeTop, expGaugeLeft + static_cast<int>(HP_GAUGE_WIDTH * expRate), expGaugeBottom, GetColor(0, 100, 255), TRUE);
	// 枠線(白)
	DrawLineBox(expGaugeLeft, expGaugeTop, expGaugeRight, expGaugeBottom, GetColor(255, 255, 255));

	// 現在のLVを表示
	DrawFormatStringToHandle(LV_TEXT_X, expGaugeTop + LV_TEXT_OFFSET_Y, GetColor(255, 0, 0), fontManager.GetPlayerUIFont(), "Lv:%d", level);
}


void Player::AnimSwitch(PlayerAnimation animNum) {

	const int nextAnim = static_cast<int>(animNum);

	// 違うアニメーションなら切り替える
	if (currentAnim != nextAnim)
	{
		// 現在のアニメーションを削除
		MV1DetachAnim(modelHandle, attachIndex);

		// アニメーションをアタッチ
		attachIndex = MV1AttachAnim(modelHandle, PLAYER_ANIM_TABLE[nextAnim].animIndex);

		// 総再生時間を取得
		totalTime = MV1GetAttachAnimTotalTime(modelHandle, attachIndex);

		// 現在のアニメーション番号を保持
		currentAnim = nextAnim;

		// 再生タイマーリセット
		animTime = 0.0f;
	}
}

void Player::Die() {

	hp = 0;
	isDead = true;
	AnimSwitch(PlayerAnimation::Death);
	deathEffect.Play(VGet(x, y + DEATH_EFFECT_Y_OFFSET, z), spriteManager.GetClip(EffectType::PlayerDeath));
	state = PlayerState::Death;
}

VECTOR Player::GetBodyEffectPosition() const {

	VECTOR pos = GetPosition();
	pos.y += BODY_EFFECT_OFFSET_Y;
	return pos;
}

VECTOR Player::GetHeadEffectPosition() const {

	VECTOR pos = GetPosition();
	pos.y += HEAD_EFFECT_OFFSET_Y;
	return pos;
}
