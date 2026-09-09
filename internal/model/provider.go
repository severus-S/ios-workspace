package model

import (
	"context"
	"errors"
	"strings"
	"unicode"
	"unicode/utf8"

	"grayime/internal/protocol"
)

type Provider interface {
	// 完整建议按模型顺序逐条回调，回调不得并发执行。
	Predict(context.Context, protocol.PredictInput, *protocol.Scene, func(protocol.Suggestion) error) error
	Analyze(context.Context, protocol.Frame) (protocol.Scene, error)
}

func ValidateSuggestion(p protocol.Suggestion, input protocol.PredictInput) error {
	if p.CandidateID != "" && p.Proposal != nil {
		return errors.New("ambiguous_prediction")
	}
	if p.CandidateID != "" {
		for _, candidate := range input.Candidates {
			if candidate.ID == p.CandidateID {
				return nil
			}
		}
		return errors.New("invalid_candidate_id")
	}
	if p.Proposal != nil {
		return ValidateProposal(*p.Proposal)
	}
	return errors.New("empty_suggestion")
}

func ValidateProposal(word protocol.Proposal) error {
	if !utf8.ValidString(word.Text) || utf8.RuneCountInString(word.Text) < 1 || utf8.RuneCountInString(word.Text) > 32 || len(word.Syllables) != utf8.RuneCountInString(word.Text) {
		return errors.New("invalid_proposal")
	}
	for _, char := range word.Text {
		if !unicode.Is(unicode.Han, char) {
			return errors.New("unsupported_proposal_text")
		}
	}
	for _, syllable := range word.Syllables {
		if len(syllable) < 1 || len(syllable) > 6 || strings.IndexFunc(syllable, func(c rune) bool { return c < 'a' || c > 'z' }) >= 0 {
			return errors.New("invalid_syllables")
		}
	}
	return nil
}

func ValidateScene(scene protocol.Scene) error {
	if len(scene.Topic) > 1024 || len(scene.Terms) > 32 || len(scene.Proposals) > 8 {
		return errors.New("invalid_scene")
	}
	for _, term := range scene.Terms {
		if term == "" || len(term) > 256 {
			return errors.New("invalid_scene_term")
		}
	}
	for _, word := range scene.Proposals {
		if err := ValidateProposal(word); err != nil {
			return err
		}
	}
	return nil
}
