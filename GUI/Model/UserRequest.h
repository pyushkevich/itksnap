#ifndef USERREQUEST_H
#define USERREQUEST_H

#include "DLSInteractionModel.h"
#include <string>
#include <variant>

/**
  The questions that the models can ask the user. Each has the facts that the
  view needs to put the question, and the type of the answer. How it is put, the
  wording, the buttons and the layout, is up to the view.

  To add a question, add a struct here and to UserRequest. The views go through
  the questions with std::visit, so they don't compile until they have it too.
  */

// The text of the annotation that was just drawn
struct AnnotationTextRequest
{
  using Answer = std::string;

  // The slice view that it was drawn in
  unsigned int view;
};

// Whether an AI brush stroke adds to the selected object or starts a new one
struct AddOrNewObjectRequest
{
  enum class Answer { ADD, NEW };

  // The stroke, with the view and the place where it was made
  DLSInteractionModel::Interaction interaction;
};

using UserRequest = std::variant<AnnotationTextRequest, AddOrNewObjectRequest>;

#endif // USERREQUEST_H
