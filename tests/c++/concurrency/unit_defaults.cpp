#include <cmath>
#include <exception>
#include <iostream>
#include <mutation++.h>
#include <string>
#include <thread>
#include <vector>
/** Load one public mechanism and read its actual forward coefficient at fixed PT. */
double coefficient(const std::string &path)
{
    Mutation::MixtureOptions options("air_5");
    options.setStateModel("ChemNonEq1T");
    options.setThermodynamicDatabase("NASA-9");
    options.setMechanism(path);
    Mutation::Mixture gas(options);
    std::vector<double> y(gas.nSpecies(), 0.);
    for (int k = 0; k < gas.nSpecies(); ++k)
        y[k] = gas.speciesName(k) == "N2" ? .79 : gas.speciesName(k) == "O2" ? .21 : 0.;
    const double state[2] = {10000., 3000.};
    gas.setState(y.data(), state, 2);
    double rate;
    gas.forwardRateCoefficients(&rate);
    return rate;
}
/** Check that omission means SI, independently of a previous loader's custom units. */
int main(int argc, char **argv)
{
    try
    {
        if (argc != 2)
            return 64;
        const std::string path = argv[1];
        const double si = coefficient(path + "/si.xml");
        const double custom = coefficient(path + "/custom.xml");
        const double omitted = coefficient(path + "/omitted.xml");
        std::cout.precision(17);
        std::cout << "{\"si\":" << si << ",\"custom\":" << custom << ",\"omitted\":" << omitted
                  << "}\n";
        if (std::abs(si / omitted - 1.) >= 1e-12)
            return 2;
        // Construct actual mechanisms concurrently, including a custom-to-default transition
        // on each reused worker. Independent setters alone do not cover loader resets.
        std::vector<std::exception_ptr> errors(4);
        std::vector<std::thread> workers;
        for (int rank = 0; rank < 4; ++rank)
            workers.emplace_back(
                [&, rank]
                {
                    try
                    {
                        for (int round = 0; round < 20; ++round)
                        {
                            const double changed = coefficient(path + "/custom.xml");
                            const double restored = coefficient(path + "/omitted.xml");
                            if (std::abs(changed / custom - 1.) > 1e-12 ||
                                std::abs(restored / si - 1.) > 1e-12)
                                throw std::runtime_error("Concurrent mechanism unit contamination");
                        }
                    }
                    catch (...)
                    {
                        errors[rank] = std::current_exception();
                    }
                });
        for (auto &worker : workers)
            worker.join();
        for (const auto &error : errors)
            if (error)
                std::rethrow_exception(error);
        return 0;
    }
    catch (const std::exception &error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
