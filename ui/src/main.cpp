/*
 * This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at https://mozilla.org/MPL/2.0/.
 */

#include "ApplicationUI.hpp"

#include <bb/cascades/Application>
#include <QTextCodec>

using namespace bb::cascades;

Q_DECL_EXPORT int main(int argc, char** argv)
{
    QTextCodec::setCodecForCStrings(QTextCodec::codecForName("UTF-8"));
    QTextCodec::setCodecForTr(QTextCodec::codecForName("UTF-8"));

    Application app(argc, argv);
    new ApplicationUI(&app);
    return Application::exec();
}
