#pragma once

enum class ERpgRestart { Hidden, Offered, Confirm, Working, Retry };
struct FRpgRestartPrompt
{
    ERpgRestart Stage = ERpgRestart::Hidden;
    void Offer() { if (Stage == ERpgRestart::Hidden) Stage = ERpgRestart::Offered; }
    void Ask() { if (Stage == ERpgRestart::Offered) Stage = ERpgRestart::Confirm; }
    void Cancel() { if (Stage == ERpgRestart::Confirm) Stage = ERpgRestart::Offered; }
    bool Begin()
    {
        if (Stage != ERpgRestart::Confirm && Stage != ERpgRestart::Retry) return false;
        Stage = ERpgRestart::Working; return true;
    }
    void Failed(bool Ended) { Stage = Ended ? ERpgRestart::Retry : ERpgRestart::Offered; }
    bool BlocksPlay() const { return Stage == ERpgRestart::Working || Stage == ERpgRestart::Retry || Stage == ERpgRestart::Confirm; }
};
